#include <algorithm>
#include <party/rules/Ownership.h>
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
                           NativePlan aPlan, PlayerId aSeller)
{
    if (aView.local != aView.host)
        return aPlan;

    // Resolve both variables before PlayerRef is substituted in the native frame.
    // A copy names its player's bag, even when the script passed it explicitly.
    const auto player = [&](uint32_t aForm) { return aForm == kPlayerRef ? apDoer : ScriptPlayer(aView, aForm); };
    const auto* self = player(aCall.self);
    const bool dress = aPlan.task == NativeTask::Dress;
    if (self && (dress || aPlan.task == NativeTask::Add) && aCall.form && aCall.form < 0xff000000)
    {
        const ItemId item{aCall.form};
        const bool sale = !dress && item == kGold && self->player == aSeller;
        if (sale)
            aPlan.nextSeller = PlayerId{};
        const auto& from = aCall.origin;
        const bool story = from && from->questFragment && !from->body && !from->equipment &&
                           !aPlan.cause.personal && !sale;
        const auto operation = dress ? GrantOperation::Equip : GrantOperation::Add;
        const auto grant = ClassifyGrant({.item = StackKey{item}, .operation = operation,
                                           .source = GrantSource::World, .target = GrantTarget::Player,
                                           .cause = story ? GrantCause::Story : GrantCause::Personal});
        if (grant == Grant::StoryGift && !(dress && (aPlan.cause.setup || aCall.preventRemoval)))
        {
            const auto op = dress ? ScriptOp::Dress : ScriptOp::Gift;
            aPlan.items = ScriptAction{op, self->player, self->body, {}, item, dress ? 1u : 0u};
            return aPlan;
        }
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
    const auto member = std::ranges::find(aView.party, action.player, &ScriptMember::player);
    if (member == aView.party.end() || (owner && owner->player != action.player))
        return {};
    if (!owner && member->body == action.character)
        return {};
    action.character = member->body;
    action.count = aRun.count;
    return action;
}
} // namespace Coop
