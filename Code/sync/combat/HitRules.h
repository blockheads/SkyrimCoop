#pragma once

#include <cstdint>

// DoDamage's rule with no engine (docs/re/systems/combat-damage.md), checked by UnitTests.
namespace HitRules
{
// Whose an actor in a hit is, on this game.
enum class Party : uint8_t
{
    None,        // no actor (a trap, a fall)
    LocalPlayer, // this game's player
    OtherPlayer, // another game's player's copy
    Local,       // this game's NPC
    Copy,        // another game's NPC's copy
};

// An object's impact (a falling rock; Actor::TakeImpactFromBody 38185, in the hit actor's own move step) is judged in
// that actor's own game, as its trap contacts are: not on another player's copy, whose step meets followed bodies.
[[nodiscard]] constexpr bool JudgesImpact(Party aHittee) noexcept
{
    return aHittee != Party::OtherPlayer;
}

// Players on one horse (each rider's own link to it, ExtraInteraction): a weapon hit between them is dropped
// (DealDamage 38627). docs/re/systems/player-mount.md.
[[nodiscard]] constexpr bool RideTogether(Party aHittee, Party aHitter, uint32_t aHitteeMount, uint32_t aHitterMount) noexcept
{
    const auto cPlayer = [](Party a) { return a == Party::LocalPlayer || a == Party::OtherPlayer; };
    return cPlayer(aHittee) && cPlayer(aHitter) && aHitteeMount != 0 && aHitteeMount == aHitterMount;
}

// What damage reaching DoDamage 37335 comes from (WorldHits::Current).
enum class Source : uint8_t
{
    Other,    // no hit: an effect's value, a reflection, a fall
    Hit,      // a hit (inside ProcessHit 38586): a swing, an arrow, an explosion, a trap, an impact
    WorldHit, // a hit with no actor aggressor: an object's projectile, a causeless explosion
};

// What this game does with a hit it saw, one predicate per hook that asks (the engine's DoDamage hooks and GameTests'
// fake engine). On this game's actor it takes what reaches it but these two drops: another player's copy's hit, which
// that player's game asked us for (Copy/Hits.cpp), and on a guest its player's copy of the host's world hit, where the
// host's verdict counts (WorldHits).
[[nodiscard]] constexpr bool CopysHitDropped(Party aHitter, Source aSource) noexcept
{
    return aSource == Source::Hit && aHitter == Party::OtherPlayer;
}

[[nodiscard]] constexpr bool GuestsWorldHitDropped(Party aHittee, Party aHitter, Source aSource, bool aGuest) noexcept
{
    return aSource == Source::WorldHit && aHitter == Party::None && aGuest && aHittee == Party::LocalPlayer;
}

// On another game's actor (Copy/Hits.cpp): our player's hit asks its owner, so does the host's world hit on another
// player's copy; the rest (a reflection off it, someone else's hit) its own game decides, the copy unchanged.
[[nodiscard]] constexpr bool AsksOwner(Party aCopy, Party aHitter, Source aSource, bool aGuest) noexcept
{
    return (aSource == Source::Hit && aHitter == Party::LocalPlayer) ||
           (aSource == Source::WorldHit && aHitter == Party::None && !aGuest && aCopy == Party::OtherPlayer);
}
} // namespace HitRules
