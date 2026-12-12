#include <cmath>
#include <maps/rules/Map.h>

namespace Coop
{
namespace
{
bool Placed(uint32_t aForm)
{
    return aForm && aForm < 0xff000000;
}
} // namespace

bool ValidMapChange(const MapChange& aChange)
{
    if (aChange.place)
        return !aChange.pin && Placed(aChange.place->reference);
    if (!aChange.pin)
        return true;
    const auto& point = *aChange.pin;
    // The world grid uses signed 16-bit cell coordinates, 4096 units per cell.
    constexpr float limit = 32768.f * 4096.f;
    return Placed(point.world) && point.x >= -limit && point.x < limit && point.y >= -limit && point.y < limit &&
           std::abs(point.z) < limit;
}

bool AdmitMapEdit(PlayerId aHost, PlayerId aSender, const ActorFacts& aActor, const MapRequest& aEdit)
{
    if (!aActor.player || aActor.owner != aSender || aActor.body != aEdit.player || !ValidMapChange(aEdit.change))
        return false;
    const auto& place = aEdit.change.place;
    // A host script can reveal a grey site or disable travel even while its player is down.
    if (place && aHost == aSender)
        return true;
    return aActor.alive && (!place || (place->visible && place->fastTravel));
}

bool ReadMapChange(bool aHosting, MarkerEvent aEvent)
{
    return Placed(aEvent.reference) && (aHosting || aEvent.nearby);
}
} // namespace Coop
