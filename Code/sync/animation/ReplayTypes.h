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

// 63587 registers the graph when it runs. Loading a graph can suspend its ragdoll passes.
[[nodiscard]] bool CanRegisterGraph(uint32_t aHandle, std::optional<int8_t> aProcessLevel);
[[nodiscard]] bool NeedsRagdollPass(bool aUpdated, bool aHasDriver, bool aSuspended);
[[nodiscard]] bool CanTakePoint(bool aPaired, bool aKillMove, bool aPairClip = false);
[[nodiscard]] bool NeedsBodyChange(GraphEvent aEvent, uint8_t aKnock);
[[nodiscard]] bool FollowsBodyEvent(GraphEvent aEvent, uint8_t aKnock, bool aDead, bool aKillMove);
[[nodiscard]] int32_t NodeChoice(const std::vector<NodePick>& aPicks, uint16_t aNode, int32_t aFallback);

// One registered graph, as its worker finds it.
struct ChannelSeen
{
    bool paired{};
    bool recording{};
    bool driving{}; // This game's player rides it.
    bool active{};  // Playback has restored it.
};
enum class GraphUse : uint8_t
{
    Native,
    Record,
    Replay
};
[[nodiscard]] GraphUse DecideGraphUse(const ChannelSeen& aSeen, bool aJob);
[[nodiscard]] GraphUse DecideEventUse(const ChannelSeen& aSeen);
[[nodiscard]] bool RecordsInput(const ChannelSeen& aSeen);
[[nodiscard]] bool ClipSlot(uint32_t aSlot);
[[nodiscard]] bool HoldsClips(uint32_t aSlot, bool aLocal);
[[nodiscard]] bool AssumesMark(bool aTracked, bool aRecording);

enum class GraphResult : uint8_t
{
    Waiting,
    Running,
    Applied,
    Failed
};
enum class ClipResult : uint8_t
{
    Pending,
    Bound,
    Failed,
    Superseded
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
    Restore,
    Perform
};
struct TimedInput
{
    GraphInput input;
    std::optional<uint64_t> due;
};
} // namespace Coop
