#pragma once
#if COOP_TEST_HARNESS
#include <animation/ReplayTypes.h>
#include <atomic>
#include <memory>
#include <span>

struct BShkbAnimationGraph;
namespace Coop::Native
{
// Same lifetime as one native graph channel. Neither graph nor batch is retained.
struct GraphObserver
{
    virtual ~GraphObserver() = default;
    virtual void Recorded(const BShkbAnimationGraph& aGraph, uint64_t aTick) = 0;
    virtual void Published(std::span<const GraphRecording> aRecords) = 0;
    virtual void Restored(const GraphCursor& aCursor) = 0;
    virtual void Replayed(const BShkbAnimationGraph* apGraph) = 0;
};
using ObserveChannel = std::shared_ptr<GraphObserver> (*)(const ActorKey&);
inline std::atomic<ObserveChannel> g_observeChannel{};
} // namespace Coop::Native
#endif
