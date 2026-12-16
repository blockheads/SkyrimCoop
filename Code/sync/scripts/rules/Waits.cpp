#include <algorithm>
#include <party/rules/Payment.h>
#include <scripts/rules/Invocation.h>
#include <scripts/rules/Orders.h>
#include <scripts/rules/Waits.h>

namespace Coop
{
namespace
{
bool CanSuspend(const ScriptView& aView, WaitingStack aStack, const ScriptCause& aCause)
{
    return aStack.number && aStack.instance && aStack.vm && aCause.world == aView.world && !aCause.departed;
}
} // namespace

bool AdmitGift(const ScriptView& aView, WaitingStack aStack, const ScriptCause& aCause, uint32_t aProvider,
               const GiftOffer& aOffer, const GiftWaits& aWaits)
{
    const auto owner = aCause.line.player;
    return CanSuspend(aView, aStack, aCause) && GiftParticipants(aView, owner, aOffer, aProvider) &&
           !aWaits.contains(owner) &&
           std::ranges::none_of(aWaits, [aStack](const auto& row) { return row.second.stack == aStack; });
}

ScriptSave SaveScripts(const ScriptWaits& aWaits, bool aSight, bool aReady, uint64_t aThrough)
{
    const bool pending =
        aSight || aWaits.placing || aWaits.posts || aWaits.stats || aWaits.grants ||
        std::ranges::any_of(aWaits.actions, [](const ScriptAction& action) { return action.count != 0; });
    // An explicit save can interrupt a gift only when it is the last obstacle.
    return {pending || aWaits.gifts, !pending && aWaits.gifts, aReady && !pending && !aWaits.gifts,
            aReady && !pending ? aThrough : 0};
}

ScriptGiftStep CloseGift(const GiftWait& aWait, uint64_t aThrough)
{
    if (aWait.offer.ticket <= aThrough)
    {
        if (aWait.step == ScriptGiftStep::Pending)
            return ScriptGiftStep::Closed;
        if (aWait.step == ScriptGiftStep::Showing)
            return ScriptGiftStep::Interrupted;
    }
    return aWait.step;
}

std::optional<GiftOffer> ShowingGift(const GiftWait* apWait)
{
    if (!apWait || apWait->step != ScriptGiftStep::Showing)
        return {};
    return apWait->offer;
}

std::optional<GiftWait> CreditGift(const GiftWait* apWait, GiftProgress aProgress)
{
    if (!apWait || apWait->offer.ticket != aProgress.ticket ||
        (apWait->step != ScriptGiftStep::Showing && apWait->step != ScriptGiftStep::Interrupted))
        return {};
    auto wait = *apWait;
    wait.value = AddGiftValue(wait.value, aProgress.value);
    if (aProgress.closed)
        wait.step = ScriptGiftStep::Closed;
    return wait;
}

GiftDelivery DeliverGift(const ScriptView& aView, const CopyView* apActors, std::optional<ScriptPost> aClosed,
                         PlayerId aPlayer, const GiftWait& aWait)
{
    using Step = ScriptGiftStep;
    const bool live = apActors && !aClosed && apActors->LivingNpc(aWait.offer.provider) &&
                      GiftParticipants(aView, aPlayer, aWait.offer, aWait.form);
    if (live && (aWait.step == Step::Pending || aWait.step == Step::Showing))
        return {true, aWait.step == Step::Pending};
    const bool cancel =
        !aClosed && (aWait.step == Step::Showing || aWait.step == Step::Interrupted || aWait.step == Step::Abandoned);
    return {false, false, cancel, aClosed != ScriptPost::Replaced && aWait.step != Step::Abandoned};
}

bool AdmitStat(const ScriptView& aView, WaitingStack aStack, const ScriptCause& aCause, const PlayerStat& aCall,
               std::span<const StatWait> aWaits)
{
    return CanSuspend(aView, aStack, aCause) && RemoteOwner(aView, aCause.line.player, aCall.body) &&
           ValidStat(aCall) && aWaits.size() < kMaxStatCalls &&
           std::ranges::find(aWaits, aStack, &StatWait::stack) == aWaits.end();
}

bool MatchStat(const StatWait& aWait, PlayerId aSender, const ActorFacts& aPlayer, const StatResult& aReply,
               uint64_t aNow)
{
    return aWait.sent && !aWait.answer && !StatExpired(aNow, *aWait.sent) &&
           AcceptStat(aWait.call, aReply, aWait.owner, aSender, aPlayer);
}

StatDelivery DeliverStat(const ScriptView& aView, const StatWait& aWait, uint64_t aNow,
                         std::optional<ScriptPost> aClosed)
{
    const bool expired = !aWait.answer && aWait.sent && StatExpired(aNow, *aWait.sent);
    const bool active = !aClosed && RemoteOwner(aView, aWait.owner, aWait.call.body);
    if (active && !expired && !aWait.answer)
        return {true, !aWait.sent};
    StatDelivery step{false, false, aClosed != ScriptPost::Replaced, expired && active};
    if (aWait.call.kind == StatKind::Query)
        step.value = active ? aWait.answer.value_or(0) : 0;
    return step;
}

StatStep AcceptStatCall(const CopyView& aView, bool aActive, const PlayerStat& aCall, uint64_t aLast, size_t aWaiting)
{
    if (!aActive || aView.here == aView.host || aCall.ticket <= aLast || aCall.body != aView.local || !ValidStat(aCall))
        return StatStep::Ignore;
    return aWaiting < kMaxStatCalls ? StatStep::Queue : StatStep::Refuse;
}

StatStep RunStatCall(const PlayerStat& aCall, ActorLife aLocal, bool aPort, bool aResult, bool aDone, uint64_t aStarted,
                     uint64_t aNow, bool aAttempted)
{
    if (aCall.body != aLocal)
        return StatStep::Ignore;
    if (aPort && !aResult && !aAttempted)
        return StatStep::Run;
    if (aPort && aResult && aDone)
        return aCall.kind == StatKind::Increment ? StatStep::Checkpoint : StatStep::Answer;
    if (aResult && !StatExpired(aNow, aStarted))
        return StatStep::Wait;
    return aCall.kind == StatKind::Increment ? StatStep::Refuse : StatStep::Failed;
}

ScriptGiftStep EndedStack::Gift(const GiftWait& aWait) const
{
    return Forget(aWait.stack) ? ScriptGiftStep::Abandoned : aWait.step;
}

bool EndedStack::Forget(WaitingStack aStack) const
{
    return instance == aStack.instance;
}

bool EndedStack::Withdraw(const ScriptPlace& aPost, const std::map<uint64_t, WaitingStack>& aPlacing)
{
    return aPost.action == PlacementAction::Create && !aPlacing.contains(aPost.ticket);
}

ScriptShutdown CloseScriptWorld(bool aReplaced)
{
    // A replaced world no longer owns any native references or VM stacks.
    return aReplaced ? ScriptShutdown{ScriptPost::Replaced} : ScriptShutdown{ScriptPost::Refused, true, true};
}
} // namespace Coop
