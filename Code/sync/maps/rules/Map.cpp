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
    if (!place)
        return aActor.alive;
    const bool hosting = aHost == aSender;
    return (hosting || aActor.alive) && ReportDiscovery(hosting, *place);
}

bool ReportDiscovery(bool aHosting, Discovery aPlace)
{
    // Read the completed native flags. Full reveals from plugins or tmm 1 count like walking there.
    return Placed(aPlace.reference) && (aHosting || (aPlace.visible && aPlace.fastTravel));
}

MapAdmission DecideMapEdit(PlayerId aHost, PlayerId aSender, const ActorFacts& aActor, const MapRequest& aEdit)
{
    if (AdmitMapEdit(aHost, aSender, aActor, aEdit))
        return MapAdmission::Admit;
    return aEdit.change.place ? MapAdmission::Drop : MapAdmission::Correct;
}

MapOutcome DecideMapOutcome(PlayerId aHost, PlayerId aSender, const MapChange& aEdit, bool aApplied,
                            const std::optional<MapChange>& aPin)
{
    if (aEdit.place)
        return aApplied ? MapOutcome::Place : MapOutcome::Nothing;
    if (!aApplied)
        return aSender == aHost ? MapOutcome::RestoreHere : MapOutcome::RestoreSender;
    // A local repeat can still supersede another pick. Compare in host receipt order only.
    return aPin == aEdit ? MapOutcome::Nothing : MapOutcome::Pin;
}

bool CanSubmitPin(const std::optional<MapPoint>& aPin, bool aAllowed, bool aAcceptingInput)
{
    // A native edit can cross a control boundary between the menu callback and delivery.
    return aAllowed && aAcceptingInput && ValidMapChange({{}, aPin});
}
} // namespace Coop
