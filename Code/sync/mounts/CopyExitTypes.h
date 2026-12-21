#pragma once
#include <core/ActorTypes.h>
#include <cstdint>
#include <optional>

namespace Coop
{
// A copy that left its saddle at sit 4 waits for its exit clip's end (42835), which restores its bones only while its
// sit is still 1-4. Replay must not lower that sit first. The main thread finishes the exit instead (39912 with 0).
struct CopyExit
{
    ActorKey key;
    uint32_t cell{};
    uint8_t sit{};
    bool operator==(const CopyExit&) const = default;
};

// What the main thread reads of the copy before finishing its exit. No key: the copy is gone or no longer this one.
struct ExitReading
{
    std::optional<ActorKey> key;
    uint32_t cell{};
    uint8_t sit{};
    bool highProcess{}; // process level 1 or lower, where 42835 calls 39912
};
} // namespace Coop
