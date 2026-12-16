#include <cmath>
#include <core/rules/Location.h>
#include <maps/rules/Markers.h>
#include <numbers>

namespace Coop
{
bool ShowsPlayer(PlayerId aLocal, PlayerId aPlayer)
{
    return aPlayer != aLocal && aPlayer != PlayerId{};
}

bool SharesMap(const Destination& aHere, const Destination& aThere)
{
    if (aHere.space || aThere.space)
        return aHere.space == aThere.space;
    return aHere.place.cell != SubjectId{} && aHere.place.cell == aThere.place.cell;
}

std::optional<float> CompassBearing(const Location& aHere, const Location& aThere)
{
    const float x = aThere.x - aHere.x;
    const float y = aThere.y - aHere.y;
    if (!std::isfinite(x) || !std::isfinite(y) || (x == 0 && y == 0))
        return {};
    const float degrees = std::atan2(x, y) * (180.f / std::numbers::pi_v<float>);
    return degrees < 0 ? degrees + 360.f : degrees;
}

std::optional<Location> MarkerLocation(ActorLife aBody, bool aAlive, const std::optional<Location>& aDisplayed,
                                       const MotionState* apMotion, const PartyMarker* apPrevious)
{
    // Follow the rendered body, including a moving ragdoll. Once gone, its last position beats a pre-fall sample.
    const bool same = apPrevious && apPrevious->body == aBody;
    if (aDisplayed && ValidLocation(*aDisplayed))
        return aDisplayed;
    if (!aAlive && same)
        return apPrevious->at.place;
    if (apMotion && apMotion->latest.body == aBody && ValidLocation(apMotion->latest.place))
        return apMotion->latest.place;
    if (same)
        return apPrevious->at.place;
    return {};
}
} // namespace Coop
