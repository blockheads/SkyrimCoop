#pragma once
#include <animation/ReplayTypes.h>
#include <copy/CopyTypes.h>
#include <deque>
#include <span>

namespace Coop
{
enum class WriterStep : uint8_t
{
    Keep,
    Assign,
    Return // To the host, who writes every graph nobody else does.
};

enum class PlayStep : uint8_t
{
    Ignore,
    Wait,
    AskAgain,
    Play
};
struct PlayPlan
{
    PlayStep step{};
    uint64_t retryAfter{};
};

enum class JobStep : uint8_t
{
    Wait,
    Finish,
    Interrupt
};

enum class ClipStep : uint8_t
{
    Wait,
    Ready,
    Interrupt
};

enum class PointAnswer : uint8_t
{
    Ignore,
    AskAgain,
    Accept
};

enum class PointSupply : uint8_t
{
    Nothing,
    Cached,
    AskWriter
};

struct ScheduledRun
{
    std::vector<TimedInput> inputs;
    std::optional<uint64_t> release; // The update every earlier waiting event belongs to.
    std::vector<size_t> waiting;     // Their indices in the previous batch.
};

struct InputStamp
{
    uint64_t update{};
    uint64_t input{};
};

struct PairChange
{
    std::vector<ActorLife> entered;
    std::vector<ActorLife> left;
};

[[nodiscard]] WriterStep DecideGraphWriter(const PlayerId* apOld, PlayerId aWriter, PlayerId aHost);
[[nodiscard]] PlayerId GraphWriter(const PlayerId* apWriter, PlayerId aOwner);
[[nodiscard]] bool OffersPoint(WorldId aWorld, const ActorKey& aKey, const std::optional<NativeGraph>& aGraph,
                               const StreamPosition* apRefresh, const GraphPoint& aPoint);
[[nodiscard]] bool AdvancesClock(const StreamPosition* apStream, const ActorLife* apActor, ActorLife aBody);
[[nodiscard]] uint64_t KeptRetry(const StreamPosition* apOld, uint64_t aRetryAfter, const GraphPoint& aPoint);

[[nodiscard]] Feed LimitBacklog(Feed aStep, size_t aWaiting, size_t aArriving);
[[nodiscard]] ScheduledRun ScheduleRun(const GraphRun& aRun, uint64_t aLastTick,
                                       const std::deque<TimedInput>& aPending);
[[nodiscard]] InputStamp StampInput(const GraphInput& aInput, uint64_t aLastTick);
[[nodiscard]] PlayPlan DecidePlay(const StreamPosition& aPosition, ActorLife aBody, bool aPaired, uint64_t aNow,
                                  uint64_t aRetryAfter);
[[nodiscard]] JobStep DecideJob(const ActorKey& aJob, const ActorKey& aActor, GraphResult aResult);
[[nodiscard]] ClipStep DecideClips(std::span<const ClipResult> aClips);
[[nodiscard]] PairChange ComparePairs(std::span<const ActorLife> aBefore, std::span<const ActorLife> aNow);
[[nodiscard]] bool BreaksReplay(const StreamPosition& aPosition, ActorLife aBody);

[[nodiscard]] PointAnswer DecidePointAnswer(const ActorRole& aActor, PlayerId aSender, const StreamPosition* apLast,
                                            bool aRefreshing, const GraphPoint& aPoint);
[[nodiscard]] PointSupply DecideSupply(PlayerId aWriter, PlayerId aViewer, const StreamPosition& aPosition,
                                       bool aCached, bool aRefreshing);
[[nodiscard]] bool DropsBacklog(size_t aBytes, uint64_t aOperations);
} // namespace Coop
