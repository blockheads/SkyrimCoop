#pragma once
#include <travel/rules/Travel.h>

namespace Coop
{
// This player's own moves: what may start, what a completion means and what a failed step does next.
// The departure, held number and completion the local game is still working on.
struct TravelWork
{
    const Landing* move{};
    bool departing{};
    uint64_t held{};
    bool completed{};
};

enum class QueuedStep : uint8_t
{
    Wait,
    Move,
    Story // The companions hear about each story leg as it begins.
};
[[nodiscard]] QueuedStep DecideQueued(const TravelWork& aWork, const Landing* apNext);

enum class LegStep : uint8_t
{
    Queue,
    Continue,
    Supersede
};
[[nodiscard]] LegStep DecideLeg(const Journey& aTrip, OrderStep aStep, const Landing* apMove, bool aQueued);
[[nodiscard]] bool AnswersHeldMove(const Journey& aTrip, PlayerId aLocal, uint64_t aHeld);
[[nodiscard]] TravelSignal DescribeDeparture(const Journey& aTrip, bool aLeader);

enum class DepartStep : uint8_t
{
    Ask,
    RunScript, // A script still gets its native completion callback.
    RefuseMap
};
struct LocalDeparture
{
    DepartStep step{};
    TravelEvent event{TravelEvent::Depart};
};
[[nodiscard]] LocalDeparture DecideLocalDeparture(const QueuedMove& aMove, bool aStory,
                                                  const std::optional<Destination>& aTarget);

enum class CompletionStep : uint8_t
{
    Ignore,
    Follower,
    Forced,
    Here,
    Arrived
};
[[nodiscard]] CompletionStep DecideCompletion(const TravelPass& aPass, const Landing* apMove);

enum class AttemptStep : uint8_t
{
    Own, // A deed becomes this player's own move. Its landing can lead a trip.
    Follow,
    Missing,
    Retry
};
struct AttemptDecision
{
    AttemptStep step{};
    uint64_t retry{};
};
// The move already counts this attempt.
[[nodiscard]] AttemptDecision DecideAttempt(const Landing& aMove, const MoveAttempt& aAttempt, uint64_t aNow);

enum class AlignStep : uint8_t
{
    Retry,
    Wait,
    Stay,
    Report
};
struct AlignmentDecision
{
    AlignStep step{};
    uint64_t retry{};
    unsigned attempts{};
};
[[nodiscard]] AlignmentDecision DecideAlignment(const Landing& aMove, bool aAligned,
                                                const std::optional<Destination>& aHere, uint64_t aNow);

[[nodiscard]] bool CanGather(bool aWanted, uint64_t aHeld, bool aQueued);
[[nodiscard]] bool CanFollow(const TravelWork& aWork);
[[nodiscard]] TravelBlock ExplainDenial(const std::optional<TravelConditions>& aConditions);

enum class MovedStep : uint8_t
{
    Ignore,
    Forced,
    Arrived
};
[[nodiscard]] MovedStep DecideMoved(const TravelPass& aReport, const TravelPass* apHeld);
} // namespace Coop
