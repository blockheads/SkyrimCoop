#pragma once
#include <maps/MapTypes.h>

namespace Coop
{
[[nodiscard]] bool SharesMap(const Destination& aHere, const Destination& aThere);
[[nodiscard]] std::optional<float> CompassBearing(const Location& aHere, const Location& aThere);
[[nodiscard]] std::optional<Location> MarkerLocation(ActorLife aBody, bool aAlive,
                                                     const std::optional<Location>& aDisplayed,
                                                     const MotionState* apMotion, const PartyMarker* apPrevious);
[[nodiscard]] bool ShowsPlayer(PlayerId aLocal, PlayerId aPlayer);
} // namespace Coop
