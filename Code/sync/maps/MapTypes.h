#pragma once
#include <Values/Map.h>
#include <Values/Travel.h>
#include <map>
#include <string>

namespace Coop
{
struct MarkerEvent
{
    uint32_t reference{};
    bool nearby{}; // The player actually walked into discovery range.
};

struct PartyMarker
{
    ActorLife body;
    std::string name;
    Destination at;
    bool localMap{};
    std::optional<float> bearing;
    bool operator==(const PartyMarker&) const = default;
};
using PartyMarkers = std::map<PlayerId, PartyMarker>;
} // namespace Coop
