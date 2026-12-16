#pragma once
#include <animation/ReplayTypes.h>
#include <atomic>
#include <memory>
#include <span>

struct BSRecursiveLock;
struct BShkbAnimationGraph;
struct hkbBehaviorGraph;
namespace Coop
{
class GraphRecorder;
class PoseTimeline;
namespace Native
{
// The channel lifetime is weak. The recorder or pose history identifies that exact writer, even on a handoff.
struct GraphObserver
{
    void (*created)(std::weak_ptr<const void>, const ActorKey&, const GraphRecorder*, const PoseTimeline&);
    void (*recorded)(const GraphRecorder&, const BShkbAnimationGraph&, uint64_t);
    void (*published)(const GraphRecorder&, std::span<const GraphRecording>);
    void (*restored)(const PoseTimeline&, const GraphCursor&);
    void (*begin)(const PoseTimeline&);
    void (*enter)(const BShkbAnimationGraph*, const hkbBehaviorGraph*);
    void (*leave)(const BShkbAnimationGraph*);
    void (*end)();
};
extern std::atomic<const GraphObserver*> g_graphObserver;
using ClipObserver = void (*)(const BSRecursiveLock&, const void*, uint32_t);
extern std::atomic<ClipObserver> g_clipObserver;
} // namespace Native
} // namespace Coop
