#include <algorithm>
#include <scripts/rules/Dispatch.h>
#include <scripts/rules/Invocation.h>
#include <scripts/rules/Orders.h>

namespace Coop
{
bool ScriptRecords::Personal(uint64_t aHandle) const
{
    // A form or alias contains the owning quest in the low word. An effect contains its actor.
    if (!aHandle || (aHandle >> 48))
        return false;
    const auto quest = static_cast<uint32_t>(aHandle);
    if (quest == kVampireQuest || quest == kWerewolfQuest)
        return true;
    return learned.contains(quest);
}

std::optional<ScriptCause> ScriptRecords::Event(const ScriptView& aView, ScriptEvent aEvent,
                                                std::optional<ScriptCause> aParent,
                                                std::optional<ScriptCause> aTimer) const
{
    if (Personal(aEvent.handle))
    {
        // Synthetic inventory changes on the host are for the story aliases only.
        if (aEvent.fromPlugin && aParent && !aParent->personal)
            return {};
        return LocalScript(aView, aEvent.name);
    }
    // The wearer is available only after the VM packs the event's arguments.
    if ((aEvent.handle >> 32) == 0xffff && ScriptMethod{{}, aEvent.name}.Equipment())
        return ScriptCause{aView.world};
    return DeliverScript(aView, aEvent, aParent, aTimer);
}

ScriptCause ScriptRecords::Query(const ScriptView& aView, std::optional<ScriptCause> aParent, uint64_t aSelf,
                                 std::span<const uint32_t> aArguments, std::string_view aName) const
{
    uint32_t actor{};
    for (const auto form : aArguments)
        if (ScriptPlayer(aView, form))
        {
            actor = form;
            break;
        }
    const bool local = Personal(aSelf) || Named(aName, "OnPlayerLoadGame") ||
                       (ScriptMethod{{}, aName}.Equipment() && !aArguments.empty() && aArguments.front() == 0x14);
    return local ? LocalScript(aView, aName) : MarkSetup(Invocation(aView, aParent, aSelf, actor, aName), aName);
}

ScriptOrigin ScriptRecords::Native(const ScriptView& aView, const ScriptStack* apStack, uint64_t aCaller,
                                   uint32_t aQuest) const
{
    const bool owned = aQuest && Personal(aQuest);
    if (apStack && apStack->cause.personal)
        return {*apStack, owned};
    if (Personal(aCaller))
        return {{LocalScript(aView, {})}, owned};
    if (apStack)
        return {*apStack, owned};
    // A loaded stack has no saved ancestry. Its actual effect or player can still identify the owner.
    auto cause = Invocation(aView, {}, aCaller, 0);
    cause.untracked = true;
    return {{cause}, owned};
}

std::optional<uint32_t> ComparedPlayer(uint32_t aLeft, uint32_t aRight)
{
    constexpr uint32_t playerRef = 0x14;
    if (aLeft != playerRef && aRight != playerRef)
        return {};
    return aLeft == playerRef ? aRight : aLeft;
}

bool MatchesPlayer(const ScriptView& aView, std::optional<ScriptCause> aCause, uint32_t aForm)
{
    const auto* actor = aCause ? Addressed(aView, *aCause) : nullptr;
    return actor && actor->copy && actor->copy->form == aForm;
}

std::optional<ScriptAction> CompletedDress(const ScriptView& aView, const NativePlan& aPlan)
{
    if (!aPlan.items || aPlan.items->operation != ScriptOp::Dress || aView.local != aView.host ||
        aPlan.cause.world != aView.world)
        return {};
    return aPlan.items;
}

std::optional<ScriptAction> RemovedItem(const ScriptView& aView, const ScriptCause& aCause, ItemId aItem,
                                        uint32_t aCount, WatchedItem aWatch)
{
    const auto* actor = Addressed(aView, aCause);
    if (aView.local != aView.host || aView.world != aCause.world || !aCount || aItem == ItemId{})
        return {};
    const auto op = aCause.personal ? ScriptOp::Personal : ScriptOp::Price;
    const bool party = op == ScriptOp::Price && PartyCost(aItem, aWatch);
    const bool stale = aCause.line.player != PlayerId{} &&
                       (!actor || actor->player != aCause.line.player || actor->body != aCause.line.character);
    if (!party && (!actor || aCause.departed || stale))
        return {};
    const auto player = party ? aCause.line.player : actor->player;
    const auto body = party ? aCause.line.character : actor->body;
    return ScriptAction{op, player, body, {}, aItem, aCount, aWatch};
}

std::optional<ScriptAction> OpenMenu(const ScriptView& aView, const ScriptCause& aCause, NativeTask aTask,
                                     uint32_t aTarget)
{
    const auto* actor = Addressed(aView, aCause);
    const auto target = aView.targets.find(aTarget);
    if (aView.local != aView.host || !actor || target == aView.targets.end())
        return {};
    const auto op = aTask == NativeTask::Training    ? ScriptOp::Training
                    : aTask == NativeTask::Inventory ? ScriptOp::Inventory
                                                     : ScriptOp::Barter;
    return ScriptAction{op, actor->player, actor->body, target->second};
}

BodyRecipients ScriptRecords::Invoke(const ScriptView& aView, const ScriptCause& aCause, const BodyMethod& aMethod,
                                     std::optional<BodyDrop> aProblem) const
{
    BodyRecipients plan;
    bool addressed{};
    for (const auto& member : aView.party)
    {
        if (!ReceivesBody(aView, member, aCause, aMethod))
            continue;
        addressed = true;
        if (member.travelling)
            plan.drops.push_back(BodyDrop::Travelling);
        else if (member.player == aView.local)
            plan.local = true; // A local method does not have to fit the wire.
        else if (!Personal(aMethod.quest))
            plan.drops.push_back(BodyDrop::Owner);
        else if (aProblem)
            plan.drops.push_back(*aProblem);
        else if (!ValidMethod(aMethod))
            plan.drops.push_back(BodyDrop::Argument);
        else
            plan.send.push_back(member.body);
    }
    if (!addressed)
        plan.drops.push_back(BodyDrop::Owner);
    return plan;
}

BodyDestination RouteBodyCall(const ScriptView& aView, ActorLife aBody, bool aActive)
{
    const auto player = std::ranges::find(aView.party, aBody, &ScriptMember::body);
    if (player != aView.party.end() && player->travelling)
        return {{}, BodyDrop::Travelling};
    if (aActive && aView.host == aView.local && player != aView.party.end() && player->player != aView.local)
        return {player->player};
    return {{}, BodyDrop::Owner};
}

std::optional<BodyDrop> ScriptRecords::Receive(const CopyView& aView, const BodyCall& aCall, bool aActive) const
{
    if (aView.here == aView.host || !Present(aView.local, aCall, aActive))
        return BodyDrop::Owner;
    if (!ValidMethod(aCall.method))
        return BodyDrop::Argument;
    return {};
}

bool ScriptRecords::Present(ActorLife aLocal, const BodyCall& aCall, bool aActive) const
{
    return aActive && aCall.body == aLocal && Personal(aCall.method.quest);
}

std::optional<ScriptAction> ScriptRecords::RequestStage(const ScriptView& aView, const ScriptCause& aCause,
                                                        uint32_t aOrigin, uint32_t aQuest, uint32_t aStage) const
{
    if (!aOrigin || !aQuest || aQuest >= 0xff000000 || aStage >= UINT16_MAX || !aCause.personal || aCause.setup ||
        aCause.departed || aView.host == aView.local || aCause.line.player != aView.local || !Addressed(aView, aCause))
        return {};
    ScriptAction order{ScriptOp::Stage, aView.local, aCause.line.character};
    order.stage = {aOrigin, aQuest, static_cast<uint16_t>(aStage)};
    if (!Personal(aOrigin) || Personal(aQuest))
        return {};
    return order;
}

StageEntry ScriptRecords::AdmitStage(bool aPort, const ScriptAction& aRequest,
                                     std::span<const PendingStage> aStages) const
{
    if (!aPort || !Personal(aRequest.stage.source) ||
        std::ranges::find(aStages, aRequest, &PendingStage::order) != aStages.end())
        return StageEntry::Ignore;
    return aStages.size() >= 16 ? StageEntry::Full : StageEntry::Queue;
}

StageDelivery ScriptRecords::DeliverStage(const ScriptView& aView, const ScriptAction& aOrder, bool aInTransit) const
{
    if (!Personal(aOrder.stage.source) || Personal(aOrder.stage.quest))
        return StageDelivery::Discard;
    return DecideStageDelivery(aView, aOrder, aInTransit);
}

ScriptMenuPlan DeliverScriptMenu(const CopyView& aView, const ScriptMenu& aMenu, bool aActive, bool aPort,
                                 std::optional<uint64_t> aWaiting, uint64_t aNow)
{
    if (!aPort || !aActive || aMenu.character != aView.local)
        return {};
    constexpr uint64_t waitMs = 2000;
    const auto since = aWaiting.value_or(aNow);
    if (aNow - since >= waitMs)
        return {MenuDelivery::Fail, since};
    const auto it = aView.actors.find(aMenu.target.actor);
    if (it != aView.actors.end())
    {
        const auto& row = it->second;
        if (row.record.player || row.record.actor.state.dead || row.record.actor.body != aMenu.target)
            return {MenuDelivery::Fail, since};
        if (row.ready && row.binding && row.binding->body == aMenu.target)
            return {MenuDelivery::Show, since, row.binding};
    }
    return {MenuDelivery::Wait, since};
}

bool ScriptRecords::GuestMethod(const ScriptView& aView, uint32_t aQuest) const
{
    return aView.local != aView.host && Personal(aQuest);
}

StageProbe ScriptRecords::HostStage(const ScriptView& aView, const StageRequest& aStage,
                                    std::optional<bool> aReferences) const
{
    if (aView.local != aView.host || !Personal(aStage.source) || Personal(aStage.quest))
        return StageProbe::Ignore;
    if (!aReferences)
        return StageProbe::Reference;
    return *aReferences ? StageProbe::Stage : StageProbe::Ignore;
}

bool StageFacts::Accept(uint16_t aStage) const
{
    return stopped || (current != aStage && (!done || repeats));
}

std::optional<ScriptCause> ScriptReplay::Parent(WorldId aWorld, const ScriptCause* apActive, bool aSameCalls,
                                                const ScriptCause* apStory, std::optional<ScriptCause> aLine)
{
    if (apActive && aSameCalls)
        return *apActive;
    if (apStory && apStory->world == aWorld)
        return *apStory;
    if (aLine && !aLine->line.judging)
        return aLine;
    return {};
}

std::optional<ScriptCause> ScriptReplay::Stat(const ScriptView& aView, const PlayerStat& aCall)
{
    if (aView.local == aView.host || aView.party.empty() || aView.party.front().body != aCall.body)
        return {};
    ScriptCause cause{aView.world};
    cause.line.player = aView.local;
    cause.line.character = aCall.body;
    cause.personal = true;
    cause.guestStat = aCall.kind;
    return cause;
}

bool ScriptReplay::SameQuest(uint64_t aCaller, uint32_t aQuest)
{
    return !(aCaller >> 48) && static_cast<uint32_t>(aCaller) == aQuest;
}

HelperRoute ScriptReplay::Helper(const ScriptInvocation& aInvocation)
{
    if (!aInvocation.cause.personal)
        return HelperRoute::Relay;
    const auto* owner = Addressed(*aInvocation.view, aInvocation.cause);
    return owner && owner->player == aInvocation.view->local && !owner->travelling ? HelperRoute::Here
                                                                                   : HelperRoute::Drop;
}

DelayedCast ScriptReplay::Cast(const ScriptView& aView, const DelayedScript& aJob, bool aActive)
{
    if (!aActive)
        return DelayedCast::Ignore;
    if (aJob.targetPlayer)
        return DelayedCast::Target;
    return aJob.cause.personal && !Addressed(aView, aJob.cause) ? DelayedCast::Ignore : DelayedCast::Original;
}

bool ScriptReplay::Menu(bool aDead, bool aDisabled, bool aProcess)
{
    return !aDead && !aDisabled && aProcess;
}

bool ScriptReplay::KnownReward(Award aKind, bool aQuiet, bool aKnown)
{
    // A late join already has the host's learned words from the ESS.
    return aQuiet && aKind == Award::TeachWord && aKnown;
}

bool ScriptWatch::Inspect(uint32_t aQuest, ItemId aItem)
{
    return aQuest && aQuest < 0xff000000 && aItem != kGold;
}

std::optional<uint32_t> ScriptWatch::Quest(uint64_t aCaller, const ScriptCause& aCause, const NativeCall& aCall,
                                           ItemId aItem)
{
    if (!aCaller || (aCaller >> 48) || aCall.destination || aCall.kind.task == NativeTask::Add || aItem == kGold)
        return {};
    const auto quest = static_cast<uint32_t>(aCaller);
    return aCause.line.info == quest ? aCause.line.quest : quest;
}

bool ScriptWatch::Alias(uint32_t aRequested, uint32_t aOwner, bool aTemporary, bool aStopped)
{
    return !aTemporary && !aStopped && (!aRequested || aOwner == aRequested);
}

FilterProbe ScriptWatch::Match(bool aEmpty, std::optional<bool> aItem)
{
    // An alias without a filter accepts even an empty query.
    if (aEmpty)
        return FilterProbe::Skip;
    if (!aItem)
        return FilterProbe::Item;
    return *aItem ? FilterProbe::Match : FilterProbe::Skip;
}

WatchedItem ScriptWatch::Select(WatchedItem aCurrent, uint32_t aQuest, uint32_t aSlot, bool aEmpty, bool aItem)
{
    // Preserve the last matching alias in the player's native alias order.
    return Match(aEmpty, aItem) == FilterProbe::Match ? WatchedItem{aQuest, aSlot} : aCurrent;
}
} // namespace Coop
