#pragma once
#include <animation/ReplayTypes.h>
#include <copy/CopyTypes.h>

namespace Coop
{
[[nodiscard]] bool CanBind(const ActorKey& aKey, const std::optional<NativeGraph>& aGraph);
[[nodiscard]] bool OwnsGraph(const ActorRole* apActor, PlayerId aSender, ActorLife aBody);
[[nodiscard]] bool CanCapture(WorldId aWorld, const ActorKey& aKey, const std::optional<NativeGraph>& aGraph,
                              GraphStreamId aStream);
[[nodiscard]] bool AcceptPoint(const StreamPosition* apPosition, const GraphPoint& aPoint);
[[nodiscard]] RunDecision DecideRun(const StreamPosition* apPosition, const GraphRun& aRun);
[[nodiscard]] ReplayStep DecideReplay(const ActorKey& aKey, const std::optional<NativeGraph>& aNative,
                                      const std::optional<ActorKey>& aInstalled, const GraphPoint* apPoint,
                                      const TimedInput* apInput, uint64_t aTick);
[[nodiscard]] bool NeedsPoint(const StreamPosition* apCurrent, const GraphPoint& aPoint);
[[nodiscard]] bool CanDisplayGraph(const Representation* apActor, ActorLife aBody);
} // namespace Coop
