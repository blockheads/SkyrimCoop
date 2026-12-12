#pragma once
#include <Values/GraphPlayback.h>
#include <core/ActorTypes.h>

namespace Coop
{
struct NativeGraph
{
    ActorKey key;
    uint32_t project{};
};

struct StreamPosition
{
    GraphCursor next;
    uint64_t tick{};
    bool interrupted{};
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
