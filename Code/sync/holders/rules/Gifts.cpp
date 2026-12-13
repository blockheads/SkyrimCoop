#include <holders/rules/Transfer.h>

namespace Coop
{
GiftAction NextGiftStep(const GiftWindow& aWindow, bool aReady, bool aVisible, uint64_t aNow)
{
    constexpr uint64_t kOpenTimeoutMs = 2000;
    const bool expired = aWindow.since && aNow - *aWindow.since >= kOpenTimeoutMs;
    const bool ours = aWindow.step != GiftStep::WaitingForCopy;
    if (aWindow.offer.cancelled || (ours && !aReady))
    {
        // A posted Show can arrive one UI pass after the stack was destroyed.
        if (aWindow.step == GiftStep::Opening && !aVisible && !expired)
            return GiftAction::Wait;
        return ours && aVisible ? GiftAction::Hide : GiftAction::Finish;
    }
    if (!ours)
    {
        if (expired)
            return GiftAction::Finish;
        return aReady && !aVisible ? GiftAction::Open : GiftAction::Wait;
    }
    if (aVisible)
        return GiftAction::Showing;
    return aWindow.step == GiftStep::Open || expired ? GiftAction::Finish : GiftAction::Wait;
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
