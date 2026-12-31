#include <party/rules/Ownership.h>
#include <scripts/rules/Invocation.h>
#include <scripts/rules/Orders.h>

namespace Coop
{
namespace
{
ActorLife OtherEnd(const ScriptView& aView, const ScriptMember* apPlayer, uint32_t aForm)
{
    if (apPlayer)
        return apPlayer->body;
    if (const auto it = aView.targets.find(aForm); it != aView.targets.end())
        return it->second;
    // A placed container has a stable form but no actor life. Only the holder port can confirm it.
    if (aForm != kPlayerRef && !IsCreated(aForm))
        return {SubjectId{aForm}};
    return {};
}

// A quest stage that hands one player an item hands it to everyone.
std::optional<ScriptAction> StoryGift(const NativeCall& aCall, const NativePlan& aPlan, const ScriptMember& aTo,
                                      bool aSale)
{
    const ItemId item{aCall.form};
    const bool dress = aPlan.task == NativeTask::Dress;
    const auto& from = aCall.origin;
    const bool story =
        from && from->questFragment && !from->body && !from->equipment && !aPlan.cause.personal && !aSale;
    const auto grant = ClassifyGrant({.item = StackKey{item},
                                      .operation = dress ? GrantOperation::Equip : GrantOperation::Add,
                                      .source = GrantSource::World,
                                      .target = GrantTarget::Player,
                                      .cause = story ? GrantCause::Story : GrantCause::Personal});
    if (grant != Grant::StoryGift || (dress && (aPlan.cause.setup || aCall.preventRemoval)))
        return {};
    return ScriptAction{dress ? ScriptOp::Dress : ScriptOp::Gift, aTo.player, aTo.body, {}, item, dress ? 1u : 0u};
}

NativePlan PlanTransfer(const ScriptView& aView, const NativeCall& aCall, const ScriptMember* apDoer, NativePlan aPlan,
                        PlayerId aSeller)
{
    // Resolve both variables before PlayerRef is substituted in the native frame.
    // A copy names its player's bag, even when the script passed it explicitly.
    const auto player = [&](uint32_t aForm) { return aForm == kPlayerRef ? apDoer : ScriptPlayer(aView, aForm); };
    const auto* self = player(aCall.self);
    const bool dress = aPlan.task == NativeTask::Dress;
    if (self && (dress || aPlan.task == NativeTask::Add) && IsFileForm(aCall.form))
    {
        const auto recipient = aCall.self == kPlayerRef ? aPlan.cause.departed.value_or(self->player) : self->player;
        const bool sale = !dress && ItemId{aCall.form} == kGold && recipient == aSeller;
        if (sale)
            aPlan.nextSeller = PlayerId{};
        if (const auto gift = StoryGift(aCall, aPlan, *self, sale))
        {
            aPlan.items = gift;
            return aPlan;
        }
    }
    if (aPlan.cause.departed)
    {
        // A world script can still move stock between a chest and an NPC.
        const auto to = aCall.destination;
        aPlan.suppress =
            self || aCall.self == kPlayerRef || (to && (to == kPlayerRef || to == aPlan.cause.copyForm || player(to)));
        return aPlan;
    }
    if (dress)
        return aPlan; // An effect or equipment script can still equip its own actor normally.
    const auto* destination = player(aCall.destination);
    const bool selfIsGuest = self && self->player != aView.host;
    const auto* guest = selfIsGuest ? self : destination;
    if (!guest || guest->player == aView.host)
        return aPlan;

    // A reference, list or game-local base cannot be exchanged as a plain item.
    // Sending it to an outfit copy would still remove it from its actual owner.
    if (!IsFileForm(aCall.form))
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

} // namespace

NativePlan PlanScriptItems(const ScriptView& aView, const NativeCall& aCall, const ScriptMember* apDoer,
                           NativePlan aPlan, PlayerId aSeller)
{
    if (aPlan.suppress || aView.local != aView.host)
        return aPlan;

    const auto& cause = aPlan.cause;
    const bool remove = aPlan.task == NativeTask::Remove;
    const bool playerRef = aCall.self == kPlayerRef;
    const auto* owner = playerRef ? apDoer : ScriptPlayer(aView, aCall.self);
    const ItemId item = aCall.kind.gold ? kGold : ItemId{aCall.form};
    const bool shared = !cause.personal && PartyCost(item, aCall.watch);

    // Even a suppressed sale consumes the following payment on this stack.
    if (remove && !cause.personal && aCall.form && item != kGold && owner)
    {
        const auto seller = playerRef ? cause.departed.value_or(owner->player) : owner->player;
        aPlan.nextSeller = shared ? PlayerId{} : seller;
    }

    if (aPlan.task == NativeTask::Add || aPlan.task == NativeTask::Dress || (remove && aCall.destination))
    {
        // A shared grant may still use Skyrim's own PlayerRef after the picker leaves.
        if (cause.departed && playerRef)
        {
            apDoer = ScriptPlayer(aView, kPlayerRef);
            aPlan.remote = false;
        }
        return PlanTransfer(aView, aCall, apDoer, aPlan, aSeller);
    }

    if (!owner || owner != apDoer)
        return aPlan;
    if (cause.departed && !shared && remove)
        aPlan.suppress = true;
    else if (!shared && owner->player == aView.local)
        return aPlan;
    else if (aPlan.task == NativeTask::Count)
        aPlan.answer = ScriptQuantity(aView, cause, item, aCall.watch);
    else if (aCall.form)
        aPlan.debit = true;
    return aPlan;
}

std::optional<ScriptAction> CompletedItem(const ScriptView& aView, const DelayedScript& aJob, ScriptItemRun aRun)
{
    if (!aJob.items || aView.local != aView.host || aView.world != aJob.cause.world || aRun.item != aJob.items->item ||
        !aRun.count || aRun.count > INT32_MAX)
        return {};
    auto action = *aJob.items;
    const bool transfer = action.operation == ScriptOp::Store || action.operation == ScriptOp::Take;
    if (aRun.source.has_value() != transfer)
        return {};
    auto bag = aRun.destination;
    if (aRun.source)
    {
        const bool store = action.operation == ScriptOp::Store;
        if (store)
            bag = *aRun.source;
        const uint32_t other = store ? aRun.destination : *aRun.source;
        if (!other || OtherEnd(aView, ScriptPlayer(aView, other), other) != action.target)
            return {};
    }

    // A return to life can retire the old copy during a wait. Never switch to a new owner.
    const auto* owner = ScriptPlayer(aView, bag);
    if (owner && owner->player != action.player)
        return {};
    action.count = aRun.count;
    if (aRun.rolled != ItemId{})
        action.item = aRun.rolled;
    // A verified story grant can outlive the copy that received the native call.
    const auto* member = aView.Member(action.player);
    if (!member)
        return action.operation == ScriptOp::Gift ? std::optional{action} : std::nullopt;
    if (!owner && member->body == action.character)
        return {};
    action.character = member->body;
    return action;
}
} // namespace Coop
