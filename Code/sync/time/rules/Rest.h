#pragma once
#include <span>
#include <string_view>
#include <time/TimeTypes.h>

namespace Coop
{
enum class RestDecision : uint8_t
{
    Ignore,
    Refuse,
    Open,
    Ready,
    Interrupt
};

struct RestReply
{
    RestDecision action;
    std::string_view refusal;
};

struct RestUpdate
{
    RestPhase phase;
    std::string_view refusal;
};

[[nodiscard]] bool ValidHours(double aHours);
[[nodiscard]] RestReply DecideRest(const ClockParty& aParty, const RestState* apRest, PlayerId aSender,
                                   const RestInput& aRequest, std::span<const RestActor> aActors);
[[nodiscard]] RestUpdate NextRest(const ClockParty& aParty, const RestState& aRest, uint64_t aIdleMs,
                                  bool aInterrupted, std::span<const RestActor> aActors);
[[nodiscard]] bool DriveRest(const RestCounter& aCounter, uint64_t aNow, uint64_t aDue, bool aInterrupted);
[[nodiscard]] uint64_t NextStepAt(uint64_t aNow, uint32_t aBefore, uint32_t aAfter);
[[nodiscard]] bool AcceptRest(const RestState* apOpen, const RestState& aReport);
[[nodiscard]] bool FollowRest(const RestState& aRest, uint32_t aPlayedTo);
} // namespace Coop
