#pragma once

#include <cstdint>

/**
 * @brief An actor's AI state may have changed in this game: its package, combat state, death or a scene (0: any actor).
 */
struct AiStateChangeEvent
{
    uint32_t ActorId{};
};

// The engine stopped a copy's held fight by itself (StopCombat 38566: a warp's AI reset): its owner's goes on it again.
struct CopyCombatStoppedEvent
{
    uint32_t ActorId{};
};
