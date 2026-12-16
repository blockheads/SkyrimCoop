#include <algorithm>
#include <core/rules/NpcSubject.h>
#include <scripts/rules/Invocation.h>
#include <scripts/rules/Placement.h>

namespace Coop
{
namespace
{
bool Valid(const ScriptPlacement& aWhat)
{
    if (!aWhat.base || aWhat.base == 7 || aWhat.base >= 0xff000000)
        return false;
    if (aWhat.actor)
        return aWhat.level <= 4 && aWhat.count == 1 && !aWhat.persistent && !aWhat.disabled;
    // PlaceAtMe returns only one handle. A ticket cannot retire the rest of a batch.
    return aWhat.level == 4 && aWhat.count == 1 && !aWhat.persistent;
}
} // namespace

std::optional<ScriptPlace> ScriptInvocation::Place(uint32_t aSelf, ScriptPlacement aWhat, uint64_t aZone) const
{
    // The placement protocol represents the default encounter zone only.
    if (aWhat.actor && aZone)
        return {};
    if (!view || view->local == view->host || aSelf != 0x14 || !cause.personal || cause.setup || cause.departed ||
        cause.world != view->world || cause.line.player != view->local || !Valid(aWhat))
        return {};
    const auto* owner = ScriptPlayer(*view, aSelf);
    if (!owner || owner->body != cause.line.character || !owner->alive || owner->travelling)
        return {};
    return ScriptPlace{owner->body, 0, aWhat};
}

const ScriptMember* PlacementOwner(const ScriptView& aView, PlayerId aSender, const ScriptPlace& aCall)
{
    if (aView.local != aView.host || aSender == aView.host || !aCall.ticket || !Valid(aCall.what))
        return nullptr;
    const auto* member = aView.Member(aSender);
    if (!member || member->body != aCall.player || !member->alive || member->travelling)
        return nullptr;
    return member;
}

bool TemporaryMarker(const ScriptPlacement& aWhat, const CreatedReference& aMade)
{
    return aMade.isStatic && !aMade.actor && !aWhat.actor && aWhat.count == 1 && !aWhat.persistent && !aWhat.disabled;
}

bool PlacementExpired(uint64_t aNow, uint64_t aStart)
{
    return aNow >= aStart && aNow - aStart >= 5000;
}

std::optional<ActorLife> PlacedActor(ObjectAddress aMade, std::span<const ActorSource> aSources)
{
    for (const auto& actor : aSources)
        if (actor.form == aMade.form && actor.handle == aMade.handle && actor.handle)
            return actor.body;
    return {};
}

std::optional<LocalPlacement> PlacedCopy(const CopyView& aView, const ScriptPlaced& aAnswer,
                                        std::optional<ObjectAddress> aObject)
{
    // A present empty result completes with None. An absent result waits for local construction.
    if (aAnswer.player != aView.local)
        return LocalPlacement{};
    if (aAnswer.actor != ActorLife{})
    {
        const auto id = aAnswer.actor.actor;
        const auto form = static_cast<uint32_t>(id);
        if (form < 0xff000000 || id != NpcSubject(form) || aAnswer.actor.life == LifeId{} ||
            aAnswer.object != ObjectId{} || aView.retired.contains({id, aAnswer.actor.life}))
            return LocalPlacement{};
        const auto it = aView.actors.find(id);
        if (it == aView.actors.end())
            return {};
        const auto& row = it->second;
        if (row.record.player || row.record.actor.body.life > aAnswer.actor.life)
            return LocalPlacement{};
        if (!row.ready || row.record.actor.body != aAnswer.actor || !row.binding ||
            row.binding->body != aAnswer.actor || row.binding->world != aView.world)
            return {};
        return LocalPlacement{row.binding};
    }
    if (aAnswer.object.form < 0xff000000 || aAnswer.object.birth == ActionId{})
        return LocalPlacement{};
    if (!aObject || !aObject->form || !aObject->handle)
        return {};
    return LocalPlacement{{}, *aObject};
}

bool AdmitPlacement(WaitingStack aStack, PlacementAction aAction, const std::map<uint64_t, WaitingStack>& aWaiting)
{
    return aStack.instance && aStack.number && aAction == PlacementAction::Create && aWaiting.size() < kMaxPlacements &&
           std::ranges::none_of(aWaiting, [aStack](const auto& row) { return row.second == aStack; });
}

bool RememberMarker(const ScriptPlaced& aAnswer, ObjectAddress aLocal)
{
    return aAnswer.marker && aLocal.form;
}

bool TrimMarkers(size_t aCount)
{
    return aCount > kMaxPlacements;
}

bool CanDisable(const ReturnedMarker& aMarker, WaitingStack aStack, uint32_t aForm)
{
    return aMarker.stack == aStack && aMarker.form == aForm;
}

PlaceEntry ReceivePlacement(bool aPlaying, PlayerId aLocal, PlayerId aSender, const ScriptPlace& aRequest,
                            uint64_t aLast, std::span<const HostPlacement> aCreations)
{
    if (!aPlaying || !aRequest.ticket || aSender == aLocal)
        return PlaceEntry::Ignore;
    if (aRequest.action != PlacementAction::Create)
        return PlaceEntry::Resolve;
    if (aRequest.ticket <= aLast)
        return PlaceEntry::Ignore;
    const auto pending = std::ranges::count(aCreations, aSender, &HostPlacement::sender);
    return std::cmp_greater_equal(pending, kMaxPlacements) ? PlaceEntry::Refuse : PlaceEntry::Queue;
}

std::optional<PlacementAction> ResolveCreation(PlayerId aSender, const ScriptPlace& aRequest,
                                               const HostPlacement& aCreation)
{
    if (aCreation.sender != aSender || aCreation.call.ticket != aRequest.ticket ||
        aCreation.call.player != aRequest.player || aCreation.call.action != PlacementAction::Create)
        return {};
    if (aRequest.action == PlacementAction::Abandon || (aRequest.action == PlacementAction::Keep && aCreation.offered))
        return aRequest.action;
    return {};
}

bool IssuedMarker(const ScriptPlace& aRequest, const ScriptPlaced& aIssued)
{
    return aRequest.action == PlacementAction::DisableMarker && aRequest.ticket == aIssued.ticket &&
           aIssued.player == aRequest.player;
}

ScriptPlacementPlan DecideScriptPlacement(const HostPlacement& aEntry, const ScriptView& aView, const CopyView& aActors,
                              std::span<const ActorSource> aSources, bool aPort, uint64_t aNow)
{
    const auto& call = aEntry.call;
    const auto* owner = PlacementOwner(aView, aEntry.sender, call);
    const ScriptPlacementPlan empty{PlaceStep::Empty, {}, {call.player, call.ticket}};
    if (call.action == PlacementAction::Abandon || !owner || PlacementExpired(aNow, aEntry.started))
        return empty;
    if (aEntry.offered)
        return {};
    if (!aEntry.made)
    {
        if (!aPort)
            return empty;
        const auto player = aActors.actors.find(owner->body.actor);
        if (!owner->copy || player == aActors.actors.end() || !player->second.ready)
            return {};
        return {PlaceStep::Create, owner->copy};
    }
    if (!aEntry.made->actor)
        return {PlaceStep::Identify};
    if (const auto actor = PlacedActor(aEntry.made->address, aSources))
        return {PlaceStep::Reply, {}, {call.player, call.ticket, *actor}};
    return {};
}

std::optional<ScriptPlaced> CreatedPlacement(const HostPlacement& aEntry)
{
    // An invalid result completes with None. Never issue a second native creation.
    if (!aEntry.made || !aEntry.made->address.handle || aEntry.made->address.form < 0xff000000)
        return ScriptPlaced{aEntry.call.player, aEntry.call.ticket};
    return {};
}

std::optional<ScriptPlaced> PlacedObject(const HostPlacement& aEntry, ObjectId aObject)
{
    if (aObject.birth == ActionId{} || !aEntry.made)
        return {};
    return ScriptPlaced{aEntry.call.player, aEntry.call.ticket, {}, aObject,
                        TemporaryMarker(aEntry.call.what, *aEntry.made)};
}

ScriptCreationResult CompletePlacement(const HostPlacement& aEntry, const std::optional<ScriptPlaced>& aReply)
{
    if (!aReply)
    {
        if (aEntry.call.action != PlacementAction::Keep)
            return {};
        return {aEntry.offered && aEntry.offered->marker ? ScriptCreationStep::Marker : ScriptCreationStep::Keep};
    }
    const bool send = aEntry.call.action == PlacementAction::Create && !aEntry.offered;
    if (aReply->actor != ActorLife{} || aReply->object.birth != ActionId{})
        return {ScriptCreationStep::Offer, send};
    return {ScriptCreationStep::Release, send};
}

PlacementPost PostPlacement(const ScriptPlace& aCall, ActorLife aLocal)
{
    return {aCall.action == PlacementAction::Create, aCall.player == aLocal};
}

bool MatchPlacement(const GuestPlacement& aWait, const ScriptPlaced& aAnswer)
{
    return aWait.player == aAnswer.player && !aWait.answer;
}

LocalPlaceStep AwaitPlacement(const GuestPlacement& aWait, ActorLife aLocal, uint64_t aNow)
{
    if (aWait.player != aLocal || PlacementExpired(aNow, aWait.started))
        return LocalPlaceStep::Empty;
    if (!aWait.answer)
        return LocalPlaceStep::Wait;
    return aWait.answer->object.birth == ActionId{} ? LocalPlaceStep::Read : LocalPlaceStep::Lookup;
}

PlacementAction PlacementAcknowledgement(bool aWaiting, bool aReturned)
{
    return aWaiting && aReturned ? PlacementAction::Keep : PlacementAction::Abandon;
}
} // namespace Coop
