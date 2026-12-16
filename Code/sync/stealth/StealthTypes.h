#pragma once
#include <Values/Detection.h>
#include <map>

namespace Coop
{
struct DetectionPass
{
    int32_t level{EyeReading::kUnseen};
    bool lineOfSight{};
    bool seen{};
    uint8_t flags{};
    bool operator==(const DetectionPass&) const = default;
};

struct Witness
{
    ActorLife body;
    int32_t level{EyeReading::kUnseen};
    bool seeing{};
    bool player{};
    bool offMeter{};
    bool teammate{};
    bool ownSummon{};
    uint32_t form{};
};

struct Detection
{
    std::vector<Witness> witnesses;
    float stealth{100.f};
};

enum class StrikeCheck : uint8_t
{
    Vanilla,
    AskVictim,
    HostReading
};

using Exposures = std::map<SubjectId, Exposure>;
} // namespace Coop
