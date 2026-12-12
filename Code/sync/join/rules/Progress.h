#pragma once
#include <join/ProgressTypes.h>
#include <optional>

namespace Coop
{
enum class ProgressBoundary : uint8_t
{
    Playing,
    Save,
    Exit
};

enum class ProgressCapture : uint8_t
{
    Wait,
    Local,
    Report
};

struct ProgressPlan
{
    ProgressCapture capture{};
    std::optional<uint64_t> dirtySince;
};

struct ProgressWrites
{
    bool local{};
    bool report{};
};

// One baseline per installed character and world. Times are monotonic milliseconds.
[[nodiscard]] bool ProgressDue(std::optional<uint64_t> aLastProbe, uint64_t aNow,
                               ProgressBoundary aBoundary = ProgressBoundary::Playing);
// Retain dirtySince until a capture and all required writes succeed. Then adopt aSeen and clear the delay.
[[nodiscard]] ProgressPlan DecideProgress(const ProgressFacts& aSaved, const ProgressFacts& aSeen,
                                          std::optional<uint64_t> aDirtySince, uint64_t aNow,
                                          ProgressBoundary aBoundary = ProgressBoundary::Playing);
// After ReadCharacter succeeds. Compare with the last success for each destination independently.
[[nodiscard]] ProgressWrites DecideProgressWrites(ProgressCapture aCapture, const CharacterSheet& aSheet,
                                                  const CharacterSheet* apLocal, const CharacterSheet* apReported);
} // namespace Coop
