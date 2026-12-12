#pragma once
#include <maps/MapTypes.h>
#include <party/ActivityTypes.h>

namespace Coop
{
[[nodiscard]] bool ValidMapChange(const MapChange& aChange);
[[nodiscard]] bool AdmitMapEdit(PlayerId aHost, PlayerId aSender, const ActorFacts& aActor, const MapRequest& aEdit);
[[nodiscard]] bool ReportDiscovery(bool aHosting, Discovery aPlace);
} // namespace Coop
