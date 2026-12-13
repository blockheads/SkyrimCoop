#include <holders/rules/Transfer.h>

namespace Coop
{
GiftAction NextGiftStep(const GiftWindow& aWindow, GiftReady aReady, bool aVisible, uint64_t aNow)
{
    constexpr uint64_t kOpenTimeoutMs = 2000;
    const bool expired = aWindow.since && aNow - *aWindow.since >= kOpenTimeoutMs;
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
        return expired ? GiftAction::Hide : GiftAction::Wait;
    }
    if (aWindow.offer.cancelled || expired)
        return GiftAction::Finish;
    if (aVisible || aReady == GiftReady::Missing)
        return GiftAction::Wait;
    if (aWindow.offer.giving || aReady == GiftReady::Stock)
        return GiftAction::Open;
    return aWindow.step == GiftStep::WaitingForCopy ? GiftAction::ReadStock : GiftAction::Wait;
}

bool MatchesGift(const HolderRequest& aRequest, const std::optional<GiftOffer>& aOffer)
{
    if (!aRequest.gift)
        return !aOffer;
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
