#include <holders/rules/Menu.h>

namespace Coop
{
GiftNoticeStep ReceiveGift(const GiftOffer& aOffer, uint64_t aLast, const std::optional<GiftWindow>& aWindow,
                           bool aPort)
{
    if (aOffer.cancelled)
    {
        if (aWindow && aWindow->offer.ticket == aOffer.ticket)
            return GiftNoticeStep::Cancel;
        if (aWindow && aWindow->next && aWindow->next->ticket == aOffer.ticket)
            return GiftNoticeStep::CancelNext;
        return GiftNoticeStep::Ignore;
    }
    if (aOffer.ticket <= aLast)
        return GiftNoticeStep::Ignore;
    if (!aPort)
        return GiftNoticeStep::Finish;
    if (!aWindow)
        return GiftNoticeStep::Open;
    if (aWindow->offer.cancelled && !aWindow->next)
        return GiftNoticeStep::Queue;
    return GiftNoticeStep::Finish;
}

bool CanPresentGift(const std::optional<GiftWindow>& aWindow, size_t aQueued)
{
    return aWindow && !aQueued;
}

GiftPlan PresentGift(const GiftWindow& aWindow, const std::optional<HolderTarget>& aTarget,
                     const std::optional<HolderTarget>& aOpen, uint64_t aList, bool aReady, bool aVisible,
                     uint64_t aNow)
{
    const bool listed = aList == aWindow.offer.ticket;
    auto ready = GiftReady::Missing;
    if (aTarget)
    {
        // The host already has the NPC's real inventory. A copy needs the supplier's list.
        ready = aTarget->copy ? GiftReady::Copy : GiftReady::Stock;
        if (listed)
            ready = aReady && aOpen && aOpen->copy == aTarget->copy ? GiftReady::Stock : GiftReady::Reading;
        else if (aOpen)
            ready = GiftReady::Busy;
    }
    const auto action = NextGiftStep(aWindow, ready, aVisible, aNow);
    if (action == GiftAction::ReadStock && (!aTarget || aOpen))
        return {GiftAction::Wait};
    if (action == GiftAction::Finish)
        return {action, listed, !aWindow.offer.cancelled, aWindow.next};
    return {action, listed && action == GiftAction::Open};
}

std::optional<uint32_t> GiftStock(const std::optional<HolderRead>& aLocal)
{
    if (!aLocal || !aLocal->handle)
        return {};
    return aLocal->handle;
}

bool CloseGiftOnExit(const std::optional<GiftWindow>& aWindow, bool aReplaced)
{
    return aWindow && !aReplaced && (aWindow->step == GiftStep::Opening || aWindow->step == GiftStep::Open);
}

GiftAction NextGiftStep(const GiftWindow& aWindow, GiftReady aReady, bool aVisible, uint64_t aNow)
{
    constexpr uint64_t kOpenTimeoutMs = 2000;
    const auto elapsed = aNow - aWindow.since.value_or(aNow);
    if (aWindow.step == GiftStep::StockRefused || aWindow.step == GiftStep::Draining)
        return GiftAction::Finish;
    if (aWindow.step == GiftStep::Hiding)
        return aVisible ? GiftAction::Wait : GiftAction::Drain;
    if (aWindow.step == GiftStep::Open && !aVisible)
        return GiftAction::Drain;
    if (aWindow.step == GiftStep::Opening || aWindow.step == GiftStep::Open)
    {
        if (aWindow.offer.cancelled || aReady == GiftReady::Missing)
            return GiftAction::Hide;
        if (aVisible)
            return GiftAction::Showing;
        // Even an expired Show may still be in the UI queue. Put its Hide behind it.
        return elapsed >= kOpenTimeoutMs ? GiftAction::Hide : GiftAction::Wait;
    }
    if (aWindow.offer.cancelled)
        return GiftAction::Finish;
    if (aReady == GiftReady::Busy)
        return GiftAction::WaitForMenu;
    // Reading and reconciling a supplier's list can take longer than posting the movie.
    const auto block =
        aWindow.offer.giving || aReady == GiftReady::Missing ? HolderBlock::Missing : HolderBlock::Reader;
    if (!RetryHolder(block, elapsed))
        return GiftAction::Finish;
    if (aVisible || aReady == GiftReady::Missing || aReady == GiftReady::Reading)
        return GiftAction::Wait;
    return aWindow.offer.giving || aReady == GiftReady::Stock ? GiftAction::Open : GiftAction::ReadStock;
}

GiftQueueStep DuringGift(PlayerId aHost, const GiftOffer& aOffer, PlayerId aSender, const HolderRequest* apRequest,
                         bool aCredited)
{
    if (!apRequest || aCredited || apRequest->barter)
        return GiftQueueStep::Stop;
    const auto& move = apRequest->move;
    if (aSender == aHost)
        return move && MatchesGift(*apRequest, aOffer) ? GiftQueueStep::SkipSelection : GiftQueueStep::Stop;
    if (apRequest->gift || apRequest->holder.life != LifeId{} || apRequest->holder.object == SubjectId{} ||
        apRequest->holder.object == aOffer.provider.actor)
        return GiftQueueStep::Stop;
    if (move && (move->action.gift || move->stack.item.HasBinding()))
        return GiftQueueStep::Stop;
    return GiftQueueStep::ServeChest;
}

bool MatchesGift(const HolderRequest& aRequest, const std::optional<GiftOffer>& aOffer)
{
    if (!aRequest.gift)
        return !aOffer && (!aRequest.move || !aRequest.move->action.gift);
    if (!aOffer || aOffer->cancelled || aRequest.gift != aOffer->ticket || aRequest.actor != aOffer->picker ||
        aRequest.barter || aRequest.holder != HolderId{aOffer->provider.actor, aOffer->provider.life})
        return false;
    if (!aRequest.move)
        return true; // The close shares the selection queue, even after a refusal.
    const auto& move = *aRequest.move;
    return IsGift(move.action) && move.action.store == aOffer->giving && !move.stack.item.quest &&
           (aOffer->showStolen || move.stack.item.owner == ItemId{});
}

} // namespace Coop
