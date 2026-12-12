#pragma once
#include <Values/Detection.h>
#include <map>

namespace Coop
{
struct Witness
{
    ActorLife body;
    int32_t level{EyeReading::kUnseen};
    bool seeing{};
    bool player{};
    bool offMeter{};
    bool teammate{};
    bool ownSummon{};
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
