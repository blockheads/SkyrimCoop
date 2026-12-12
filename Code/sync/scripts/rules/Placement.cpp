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

std::optional<ScriptPlace> ScriptInvocation::Place(uint32_t aSelf, ScriptPlacement aWhat) const
{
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
    const auto member = std::ranges::find(aView.party, aSender, &ScriptMember::player);
    if (member == aView.party.end() || member->body != aCall.player || !member->alive || member->travelling)
        return nullptr;
    return &*member;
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
} // namespace Coop
