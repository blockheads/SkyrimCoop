#pragma once
#include <Values/GraphPlayback.h>
#include <core/ActorTypes.h>
#include <variant>

namespace Coop
{
// Only the engine can resolve an event number against this behaviour project.
// A visible copy's idle waiting on its files: it asked its owner again, took the answer or kept its order.
enum class IdleRefresh : uint8_t
{
    Asked,
    Taken,
    Refused,
    Recovered // A new generation or a cursor ahead of the queue took the stream by the ordinary rule.
};

enum class GraphEvent : uint8_t
{
    Missing,
    Sent,
    Ragdoll,
    GetUpBegin
};

// 63587 registers the graph when it runs. Loading a graph can suspend its ragdoll passes.
[[nodiscard]] bool NeedsRagdollPass(bool aUpdated, bool aHasDriver, bool aSuspended);
[[nodiscard]] bool CanTakePoint(bool aPaired, bool aKillMove, int32_t aWaitingEvents);
[[nodiscard]] bool NeedsBodyChange(GraphEvent aEvent, uint8_t aKnock);
[[nodiscard]] int32_t NodeChoice(const std::vector<NodePick>& aPicks, uint16_t aNode, int32_t aFallback);

// Who keeps a copy's bound clip files.
enum class ClipHolder : uint8_t
{
    Process, // The actor's AIProcess (40055). The engine can release them.
    Copy     // Our own set, until the next one of its slot or the copy's end.
};

struct NativeGraph
{
    ActorKey key;
    uint32_t project{};
};

struct GraphRecording
{
    ActorKey key;
    std::variant<GraphPoint, GraphRun> data;
};

enum class Feed : uint8_t
{
    Reject,
    Append,
    Interrupt
};
struct RunDecision
{
    Feed step{};
    StreamPosition after;
};

enum class ReplayStep : uint8_t
{
    Wait,
    Refresh,
    Prepare, // The point is for this graph and not due yet.
    Restore,
    Perform
};
struct TimedInput
{
    GraphInput input;
    std::optional<uint64_t> due;
};
} // namespace Coop
