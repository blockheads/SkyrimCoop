#include <cmath>
#include <maps/rules/Map.h>

namespace Coop
{
bool ValidMapChange(const MapChange& aChange)
{
    if (aChange.place)
        return !aChange.pin && IsFileForm(aChange.place->reference);
    if (!aChange.pin)
        return true;
    const auto& point = *aChange.pin;
    // The world grid uses signed 16-bit cell coordinates, 4096 units per cell.
    constexpr float limit = 32768.f * 4096.f;
    return IsFileForm(point.world) && point.x >= -limit && point.x < limit && point.y >= -limit && point.y < limit &&
           std::abs(point.z) < limit;
}

bool AdmitMapEdit(PlayerId aHost, PlayerId aSender, const ActorFacts& aActor, const MapRequest& aEdit)
{
    if (!aActor.player || !aActor.OwnedBy(aSender, aEdit.player) || !ValidMapChange(aEdit.change))
        return false;
    const auto& place = aEdit.change.place;
    // A host script can reveal a grey site or disable travel even while its player is down.
    if (!place)
        return aActor.alive;
    const bool hosting = aHost == aSender;
    return (hosting || aActor.alive) && ReportDiscovery(hosting, *place);
}

bool ReportDiscovery(bool aHosting, Discovery aPlace)
{
    // Read the completed native flags. Full reveals from plugins or tmm 1 count like walking there.
    return IsFileForm(aPlace.reference) && (aHosting || (aPlace.visible && aPlace.fastTravel));
}
} // namespace Coop
