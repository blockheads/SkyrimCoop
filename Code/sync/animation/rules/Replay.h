#pragma once
#include <animation/ReplayTypes.h>
#include <copy/CopyTypes.h>
#include <core/rules/Playback.h>
#include <deque>

namespace Coop
{
// An interrupted stream asks again if the response never arrives.
[[nodiscard]] std::optional<uint64_t> RetryPoint(uint64_t aNow, uint64_t aRetryAfter);
[[nodiscard]] std::vector<uint32_t> StaleProps(const std::vector<GraphProp>& aHeld,
                                               const std::vector<GraphProp>& aTarget);
[[nodiscard]] bool CanBind(const ActorKey& aKey, const std::optional<NativeGraph>& aGraph);
[[nodiscard]] ClipHolder HolderOf(const ClipSet& aClip);
[[nodiscard]] bool OwnsGraph(const ActorRole& aActor, PlayerId aSender, ActorLife aBody);
[[nodiscard]] bool CanCapture(WorldId aWorld, const ActorKey& aKey, const std::optional<NativeGraph>& aGraph,
                              GraphStreamId aStream);
[[nodiscard]] bool CanEndGraph(const StreamPosition& aCurrent, GraphStreamId aStream);
[[nodiscard]] bool AcceptPoint(const StreamPosition* apPosition, const GraphPoint& aPoint);
[[nodiscard]] RunDecision DecideRun(const StreamPosition* apPosition, const GraphRun& aRun);
[[nodiscard]] ReplayStep DecideReplay(const ActorKey& aKey, const std::optional<NativeGraph>& aNative,
                                      const std::optional<ActorKey>& aInstalled, const GraphPoint* apPoint,
                                      const TimedInput* apInput, PlaybackFrame aFrame);
[[nodiscard]] bool NeedsArrivalPoint(const std::deque<TimedInput>& aInputs, uint64_t aLatest);
// A visible copy asks again only while its point waits on files behind over a second of plain steps in one idle.
[[nodiscard]] bool QuietBacklog(const GraphPoint& aWaiting, const std::deque<TimedInput>& aInputs, uint64_t aLatest,
                                bool aPaired);
// The answer replaces that point only as the same idle, with nothing but steps queued meanwhile.
[[nodiscard]] bool ReplacesWaitingIdle(const GraphPoint& aWaiting, const std::deque<TimedInput>& aInputs,
                                       uint64_t aLatest, const GraphPoint& aFresh, bool aPaired);
// The tick of the last update that is due, or the one already played.
[[nodiscard]] uint64_t DueThrough(const std::deque<TimedInput>& aInputs, PlaybackFrame aFrame, uint64_t aPlayed);
// Whether the next graph job holds every input that is due, as it does for a visible copy that keeps up.
[[nodiscard]] bool LevelWithPlayback(const std::deque<TimedInput>& aInputs, PlaybackFrame aFrame);
// A passing action is over before the fresh point comes. A lasting idle's files serve that point too.
[[nodiscard]] bool AwaitsFreshPoint(bool aBehind, bool aLoading, const GraphPoint& aPoint);
// The next graph job stops at a file load or the first operation beyond the presentation clock.
[[nodiscard]] size_t DueInputs(const std::deque<TimedInput>& aInputs, PlaybackFrame aFrame);
[[nodiscard]] bool NeedsPoint(const StreamPosition* apCurrent, const GraphPoint& aPoint);
} // namespace Coop
