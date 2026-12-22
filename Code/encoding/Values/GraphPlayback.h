#pragma once
#include <Values/GraphState.h>
#include <Values/Identity.h>
#include <Wire/Archive.h>
#include <optional>
#include <string>
#include <vector>

namespace Coop
{
// The owner's logical graph incarnation, independent of each game's local graph registration.
struct GraphStreamId
{
    ActorLife body{};
    uint64_t generation{};
    template <class T> void Fields(T& a) noexcept
    {
        a(body, generation);
    }
    bool operator==(const GraphStreamId&) const = default;
};

// Skyrim's idle slots whose files a point names: an action, an interaction's instant idle, a movement idle.
inline constexpr uint8_t kActionSlot = 3, kInstantSlot = 4, kMovementSlot = 47;

struct ClipSet
{
    uint8_t slot{};
    std::string event;
    template <class T> void Fields(T& a) noexcept
    {
        a(slot, event);
    }
    bool operator==(const ClipSet&) const = default;
};

struct GraphVariables
{
    std::vector<uint32_t> words;
    uint32_t seed{};
    uint32_t random{};
    uint8_t sit{};
    template <class T> void Fields(T& a) noexcept
    {
        a(Wire::List(words, 65536), seed, random, sit);
    }
    bool operator==(const GraphVariables&) const = default;
};

// Count operations too. Two events may arrive in separate runs before one update.
struct GraphCursor
{
    GraphStreamId stream;
    uint64_t operation{};
    uint64_t update{};
    template <class T> void Fields(T& a) noexcept
    {
        a(stream, operation, update);
    }
    bool operator==(const GraphCursor&) const = default;
};

// The owner must capture at least this far into the stream to satisfy a refresh.
enum class GraphPhase : uint8_t
{
    Playing,
    Interrupted,
    Ended
};

struct StreamPosition
{
    GraphCursor next;
    uint64_t tick{};
    GraphPhase state{};
    template <class T> void Fields(T& a) noexcept
    {
        a(next, tick, state);
    }
    bool operator==(const StreamPosition&) const = default;
};

struct GraphProp
{
    uint32_t form{};
    bool drawn{};
    template <class T> void Fields(T& a) noexcept
    {
        a(form, drawn);
    }
    bool operator==(const GraphProp&) const = default;
};

struct GraphPoint
{
    GraphCursor next;
    uint64_t tick{};
    uint32_t project{};
    GraphState::Snapshot state;
    GraphVariables variables;
    std::vector<ClipSet> clips;
    std::vector<GraphProp> props;
    bool activeNodesChanged{};
    template <class T> void Fields(T& a) noexcept
    {
        a(next, tick, project, Wire::Blob(state, GraphState::kMaxSnapshotBytes), variables, Wire::List(clips, 8),
          Wire::List(props, 16), activeNodesChanged);
    }
    bool operator==(const GraphPoint&) const = default;
};

enum class GraphOperation : uint8_t
{
    Event,
    Update,
    Generate,
    Load
};
struct WordChange
{
    uint16_t index{};
    uint32_t value{};
    template <class T> void Fields(T& a) noexcept
    {
        a(index, value);
    }
    bool operator==(const WordChange&) const = default;
};

struct NodePick
{
    uint16_t node{};
    int32_t value{};
    template <class T> void Fields(T& a) noexcept
    {
        a(node, value);
    }
    bool operator==(const NodePick&) const = default;
};

struct GraphInput
{
    GraphOperation kind{};
    uint64_t tick{};
    float step{};
    uint16_t event{};
    GraphVariables variables;
    ClipSet clip;
    // The first step after a restore always carries a full baseline.
    bool incremental{};
    std::vector<WordChange> changes;
    std::vector<NodePick> picks;
    template <class T> void Fields(T& a) noexcept
    {
        a(kind);
        if (kind == GraphOperation::Update)
            a(tick, step, Wire::List(picks, 256));
        if (kind == GraphOperation::Event)
            a(event);
        if (kind == GraphOperation::Event || kind == GraphOperation::Update)
        {
            a(incremental);
            if (incremental)
                a(variables.seed, variables.random, variables.sit, Wire::List(changes, 65536));
            else
                a(variables);
        }
        if (kind == GraphOperation::Load)
            a(clip);
    }
    bool operator==(const GraphInput&) const = default;
};

struct GraphRun
{
    GraphCursor first;
    std::vector<GraphInput> inputs;
    template <class T> void Fields(T& a) noexcept
    {
        a(first, Wire::List(inputs, 1024));
    }
    bool operator==(const GraphRun&) const = default;
};
} // namespace Coop
