#pragma once

#include <Projectiles/Projectile.h>

// Our combat calls on engine objects (future hooks/combat). Each lives beside the hook it passes.
namespace CombatCalls
{
// Skyrim's own launch, past our hook: not sent (Projectiles/Projectile.cpp, 44108). Null if it failed.
BSPointerHandle<Projectile>* Launch(BSPointerHandle<Projectile>* apResult, Projectile::LaunchData& apLaunchData) noexcept;
// An object's projectile (no actor shooter) hitting a reference on this thread (44204): its enchantment's cast.
[[nodiscard]] bool WorldImpact() noexcept;
} // namespace CombatCalls
