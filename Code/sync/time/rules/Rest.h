#pragma once
#include <time/TimeTypes.h>

namespace Coop
{
enum class RestDecision
{
    Ignore,
    Refuse,
    Open,
    Ready,
    Interrupt
};

[[nodiscard]] bool ValidHours(double aHours);
[[nodiscard]] RestDecision DecideRest(const ClockParty& aParty, const RestState* apRest, PlayerId aSender,
                                     const RestInput& aRequest);
[[nodiscard]] RestPhase NextRest(const ClockParty& aParty, const RestState& aRest, uint64_t aIdleMs,
                                 bool aInterrupted);
[[nodiscard]] bool DriveRest(const RestCounter& aCounter, uint64_t aNow, uint64_t aDue, bool aInterrupted);
[[nodiscard]] uint64_t NextStepAt(uint64_t aNow, uint32_t aBefore, uint32_t aAfter);
[[nodiscard]] bool AcceptRest(const RestState* apOpen, const RestState& aReport);
[[nodiscard]] bool FollowRest(const RestState& aRest, uint32_t aPlayedTo);
} // namespace Coop
