#pragma once
#include <maps/MapTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool ValidMapChange(const MapChange& aChange);
[[nodiscard]] bool AdmitMapEdit(PlayerId aHost, PlayerId aSender, const ActorFacts& aActor, const MapRequest& aEdit);
[[nodiscard]] bool ReportDiscovery(bool aHosting, Discovery aPlace);

// The picker already ran Skyrim's call. A refused pin waits its turn for a correction, a refused discovery does not.
enum class MapAdmission : uint8_t
{
    Drop,
    Correct,
    Admit
};
[[nodiscard]] MapAdmission DecideMapEdit(PlayerId aHost, PlayerId aSender, const ActorFacts& aActor,
                                         const MapRequest& aEdit);

enum class MapOutcome : uint8_t
{
    Nothing,
    RestoreHere,
    RestoreSender,
    Place,
    Pin
};
[[nodiscard]] MapOutcome DecideMapOutcome(PlayerId aHost, PlayerId aSender, const MapChange& aEdit, bool aApplied,
                                          const std::optional<MapChange>& aPin);
[[nodiscard]] bool CanSubmitPin(const std::optional<MapPoint>& aPin, bool aAllowed, bool aAcceptingInput);
} // namespace Coop
