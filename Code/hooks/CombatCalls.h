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
// Taken by this game for a claimed kill move: the copy's scripted deferred kill kept (its clip's KillActor only counts,
// 37896), its pose held from there; or released: the hold ended, its counted kills dropped (40036 would queue one).
void HoldKill(Actor& aActor, bool aHold) noexcept;
// Dies now, credited to apKiller: the hold ended, then KillImpl.
void KillBy(Actor& aActor, Actor* apKiller) noexcept;
// The engine's "angry with the player" exists only for its own player. For another game's player, an actor pushed past
// its friendly-hit tolerance is marked angry with that player's character here, and Actor::IsHostileToActor reports it
// hostile (Combat/PartyAggro.cpp).
void MarkAngryWithRemotePlayer(const Actor* apActor, const Actor* apRemotePlayer) noexcept;
} // namespace CombatCalls
