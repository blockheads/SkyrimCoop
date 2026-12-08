#pragma once

#include <cstdint>
#include <optional>

// TESDeathEvent (dying and dead), a successful Resurrect, or a reanimation (Character 38820): read on the main thread.
struct ActorDeathChangeEvent
{
    uint32_t FormId{};
    bool Final = true;
    bool Resurrected = false;
    std::optional<uint64_t> ActionTick;
    bool Reanimated = false; // up in life state 4 (a Reanimate effect): no Resurrect, its graph kept
};

struct DeathActionReplayedEvent
{
    uint32_t FormId;
    uint64_t Tick;
};
