#pragma once
#include <Values/GraphPlayback.h>
#include <core/ActorTypes.h>
#include <variant>

namespace Coop
{
// Only the engine can resolve an event number against this behaviour project.
enum class GraphEvent : uint8_t
{
    Missing,
    Sent,
    Ragdoll,
    GetUpBegin
};

[[nodiscard]] bool CanTakePoint(bool aPaired, bool aKillMove);
[[nodiscard]] bool NeedsBodyChange(GraphEvent aEvent, uint8_t aKnock);
[[nodiscard]] int32_t NodeChoice(const std::vector<NodePick>& aPicks, uint16_t aNode, int32_t aFallback);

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
    Restore,
    Perform
};
struct TimedInput
{
    GraphInput input;
    std::optional<uint64_t> due;
};
} // namespace Coop
