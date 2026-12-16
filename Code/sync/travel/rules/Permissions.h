#pragma once
#include <copy/CopyTypes.h>
#include <travel/TravelTypes.h>

namespace Coop
{
[[nodiscard]] inline bool OwnsTravelBody(const ActorRole* apRole, PlayerId aPlayer, ActorLife aBody)
{
    return apRole && apRole->player && apRole->owner == aPlayer && apRole->body == aBody;
}
[[nodiscard]] inline bool AcceptGuestMove(const GuestMove& aMove, WorldId aWorld, bool aPlaying,
                                          const ActorRole* apRole)
{
    return aPlaying && aMove.world == aWorld && OwnsTravelBody(apRole, aMove.player, aMove.body);
}
enum class TravelReview : uint8_t
{
    Decline,
    Observe,
    CheckCombat
};
[[nodiscard]] inline TravelReview ReviewTravel(PlayerId aSender, const TravelRequest& aRequest, const ActorRole* apRole,
                                               bool aChecking)
{
    if (!OwnsTravelBody(apRole, aSender, aRequest.body))
        return TravelReview::Decline;
    if (aRequest.event == TravelEvent::Fast || (aRequest.event == TravelEvent::Checked && aChecking))
        return TravelReview::CheckCombat;
    return TravelReview::Observe;
}
struct TripEffects
{
    bool endConversation{};
    bool notifyFollowers{};
};
[[nodiscard]] inline TripEffects StartTrip(bool aPersonal)
{
    return {!aPersonal, true};
}
} // namespace Coop
