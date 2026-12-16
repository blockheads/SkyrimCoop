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

enum class RestDelivery : uint8_t { Quiet, Broadcast, Private };
struct RestTick
{
    RestState state;
    uint64_t since{}, next{};
    RestDelivery delivery{};
    bool finished{};
    std::string_view refusal;
};

struct RestPlayback
{
    bool begin{}, cancel{}, follow{};
};

enum class RestReportStep : uint8_t { Apply, Refused, Ignore };

[[nodiscard]] RestTick CountdownRest(const ClockParty& aParty, const RestState& aRest, bool aOpened, bool aInterrupted,
    uint64_t aSince, uint64_t aNext, uint64_t aNow, std::optional<RestCounter> aCounter, const TimeModel& aCalendar,
    std::span<const RestActor> aActors);
[[nodiscard]] uint32_t ElapsedRest(const std::optional<RestState>& aRest, std::optional<RestCounter> aCounter);
[[nodiscard]] bool StartRestChoice(bool aPlaying, uint64_t aPending,
                                   const std::optional<RestState>& aRest, RestChoice aChoice);
[[nodiscard]] std::optional<RestInput> CancelChoice(const std::optional<RestState>& aRest, uint64_t aPending);
[[nodiscard]] RestPlayback PlayRest(const RestState& aReport, uint32_t aRemaining, bool aGuest, bool aStarted,
                                     std::optional<bool> aBegan = {});
[[nodiscard]] RestReportStep RestReport(const RestState& aReport, uint64_t aPending, PlayerId aLocal);
[[nodiscard]] bool CloseRefusal(std::optional<uint64_t> aRefused, uint64_t aPending);

} // namespace Coop
