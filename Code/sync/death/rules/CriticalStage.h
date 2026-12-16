#pragma once

#include <cstdint>
#include <optional>

// Actor critical stages (Actor+0xF0; CommonLibSSE-NG ACTOR_CRITICAL_STAGE), set by Actor::SetCriticalStage (37615)
// and applied by 37616 (docs/re/systems/death-disintegrate.md).
namespace CriticalStage
{
constexpr uint32_t kNone = 0;
constexpr uint32_t kGooStart = 1;
constexpr uint32_t kGooEnd = 2;
constexpr uint32_t kDisintegrateStart = 3;
constexpr uint32_t kDisintegrateEnd = 4;

// 37616 sets the actor's 3D to none: an ash pile or goo takes its place.
[[nodiscard]] constexpr bool RemovesBody(uint32_t aStage) noexcept
{
    return aStage == kGooEnd || aStage == kDisintegrateEnd;
}

// Protect the local player and player copies. Losing its own 3D froze the game in the original duo run.
[[nodiscard]] constexpr bool Takes(bool aPlayer, uint32_t aStage) noexcept
{
    return !aPlayer || aStage == kNone;
}

// What the refused stage would have done to the body, as the engine shows it: hidden while it lies dead. A stage
// arriving after the revive (the ash script waits twice before its end) hides nothing.
[[nodiscard]] constexpr bool HidesBody(bool aThisGamesPlayer, bool aDead, uint32_t aStage) noexcept
{
    return aThisGamesPlayer && aDead && RemovesBody(aStage);
}

// Whether a marked body is kept hidden; alive (a revive or a load went past), the mark is dropped.
[[nodiscard]] constexpr bool KeepsBodyHidden(bool aMarked, bool aDead) noexcept
{
    return aMarked && aDead;
}

// When the models are changing the adapter cannot safely report a fresh death state.
[[nodiscard]] constexpr bool HidesMarkedBody(std::optional<bool> aDead) noexcept
{
    return aDead && KeepsBodyHidden(true, *aDead);
}

// Actor.AttachAshPile (54655): a player that keeps its body leaves no ash pile.
[[nodiscard]] constexpr bool TakesAshPile(bool aPlayer) noexcept
{
    return !aPlayer;
}
} // namespace CriticalStage
