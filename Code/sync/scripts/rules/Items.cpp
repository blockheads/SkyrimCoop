#include <algorithm>
#include <scripts/rules/Invocation.h>

namespace Coop
{
namespace
{
constexpr uint32_t kPlayerRef = 0x14;

ActorLife OtherEnd(const ScriptView& aView, const ScriptMember* apPlayer, uint32_t aForm)
{
    if (apPlayer)
        return apPlayer->body;
    if (const auto it = aView.targets.find(aForm); it != aView.targets.end())
        return it->second;
    // A placed container has a stable form but no actor life. Only the holder port can confirm it.
    if (aForm != kPlayerRef && aForm < 0xff000000)
        return {SubjectId{aForm}};
    return {};
}
} // namespace

NativePlan PlanScriptItems(const ScriptView& aView, const NativeCall& aCall, const ScriptMember* apDoer,
                           NativePlan aPlan)
{
    if (aView.local != aView.host)
        return aPlan;

    // Resolve both variables before PlayerRef is substituted in the native frame.
    // A copy names its player's bag, even when the script passed it explicitly.
    const auto player = [&](uint32_t aForm) { return aForm == kPlayerRef ? apDoer : ScriptPlayer(aView, aForm); };
    const auto* self = player(aCall.self);
    const auto* destination = player(aCall.destination);
    const bool selfIsGuest = self && self->player != aView.host;
    const auto* guest = selfIsGuest ? self : destination;
    if (!guest || guest->player == aView.host)
        return aPlan;

    // A reference, list or game-local base cannot be exchanged as a plain item.
    // Sending it to an outfit copy would still remove it from its actual owner.
    if (!aCall.form || aCall.form >= 0xff000000)
    {
        aPlan.suppress = true;
        return aPlan;
    }
    ScriptAction action{ScriptOp::Add, guest->player, guest->body, {}, ItemId{aCall.form}};
    if (aPlan.task == NativeTask::Remove)
    {
        action.operation = selfIsGuest ? ScriptOp::Store : ScriptOp::Take;
        action.target =
            selfIsGuest ? OtherEnd(aView, destination, aCall.destination) : OtherEnd(aView, self, aCall.self);
        if (action.target == ActorLife{} || action.target == guest->body)
        {
            aPlan.suppress = true;
            return aPlan;
        }
    }
    aPlan.items = action;
    return aPlan;
}

std::optional<ScriptAction> CompletedItem(const ScriptView& aView, const DelayedScript& aJob, ItemId aItem,
                                          uint32_t aCount)
{
    if (!aJob.items || aView.local != aView.host || aView.world != aJob.cause.world || aItem != aJob.items->item ||
        !aCount || aCount > INT32_MAX)
        return {};
    auto action = *aJob.items;
    // The doer can return to life during a wait. Never redirect a departed player's bag to the host.
    const auto member = std::ranges::find(aView.party, action.player, &ScriptMember::player);
    if (member == aView.party.end())
        return {};
    action.character = member->body;
    action.count = aCount;
    return action;
}
} // namespace Coop
