#pragma once

#include <Projectiles/Projectile.h>

struct Actor;

// Our combat calls on engine objects (future hooks/combat). Each lives beside the hook it passes.
namespace CombatCalls
{
// Skyrim's own launch, past our hook: not sent (Projectiles/Projectile.cpp, 44108). Null if it failed.
BSPointerHandle<Projectile>* Launch(BSPointerHandle<Projectile>* apResult, Projectile::LaunchData& apLaunchData) noexcept;
// An object's projectile (no actor shooter) hitting a reference on this thread (44204): its enchantment's cast.
[[nodiscard]] bool WorldImpact() noexcept;
// A copy this game took: its scripted deferred kill ends (40036). For a claim (aForClaim) a kill it counted runs,
// credited to g_thePlayer (a blow struck before the grant), and its fight stays its owners'; else the kill is dropped.
void EndCopyKillHold(Actor& aActor, bool aForClaim) noexcept;
// The engine's "angry with the player" exists only for its own player. For another game's player, an actor pushed past
// its friendly-hit tolerance is marked angry with that player's character here, and Actor::IsHostileToActor reports it
// hostile (Combat/PartyAggro.cpp).
void MarkAngryWithRemotePlayer(const Actor* apActor, const Actor* apRemotePlayer) noexcept;
} // namespace CombatCalls
