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
[[nodiscard]] RestPhase NextRest(const ClockParty& aParty, PlayerId aHost, const RestState& aRest, uint64_t aIdleMs,
                                 bool aInterrupted);
[[nodiscard]] bool AcceptRest(const RestState* apOpen, const RestState& aReport);
[[nodiscard]] bool FollowRest(const RestState& aRest, uint32_t aPlayedTo);
} // namespace Coop
