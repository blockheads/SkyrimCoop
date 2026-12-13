#include <algorithm>
#include <holders/rules/Transfer.h>

namespace Coop
{
GiftAction NextGiftStep(const GiftWindow& aWindow, bool aReady, bool aVisible, uint64_t aNow)
{
    const bool expired = aWindow.since && aNow - *aWindow.since >= 2000;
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

int32_t AddGiftValue(int32_t aTotal, int32_t aUnit, int32_t aMoved)
{
    const auto count = aMoved < 0 ? -static_cast<int64_t>(aMoved) : aMoved;
    const auto value = count * std::max(0, aUnit);
    return static_cast<int32_t>(std::min<int64_t>(INT32_MAX, aTotal + value));
}
} // namespace Coop
