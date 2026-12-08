#pragma once

#include <cstdint>

// HookDamageActor's rule with no engine (docs/re/systems/combat-damage.md): what this game does with a hit it saw.
// Checked by UnitTests; the hook and GameTests' fake engine both follow it.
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

enum class Route : uint8_t
{
    Apply,    // the owner takes it here
    AskOwner, // our player's hit on another game's actor: a request to its owner, the copy unchanged
    Mirror,   // another game's actor, hit by someone else: its own game decides, the copy unchanged
    Drop,     // our actor's copy of a hit another game decides: that game asked us, or the host's verdict counts
};

// What damage reaching DoDamage 37335 comes from (WorldHits::Current).
enum class Source : uint8_t
{
    Other,    // no hit: an effect's value, a reflection, a fall
    Hit,      // a hit (inside ProcessHit 38586): a swing, an arrow, an explosion, a trap, an impact
    WorldHit, // a hit with no actor aggressor: an object's projectile, a causeless explosion
};

// On this game's actor: it takes what reaches it, except another player's copy's hit (its replayed swing or arrow, its
// relaunched spell's explosion: that player's game asked us) and, on a guest, its player's copy of the host's world hit.
[[nodiscard]] constexpr Route OnOwned(bool aThisPlayer, Party aHitter, Source aSource, bool aGuest) noexcept
{
    if (aSource == Source::Hit && aHitter == Party::OtherPlayer)
        return Route::Drop;
    if (aSource == Source::WorldHit && aHitter == Party::None && aGuest && aThisPlayer)
        return Route::Drop;
    return Route::Apply;
}

// On another game's actor: our player's hit asks its owner, so does the host's world hit on another player's copy; the
// rest (a reflection off it, someone else's hit) its own game decides.
[[nodiscard]] constexpr Route OnCopy(bool aPlayer, Party aHitter, Source aSource, bool aGuest) noexcept
{
    if (aSource == Source::Hit && aHitter == Party::LocalPlayer)
        return Route::AskOwner;
    if (aSource == Source::WorldHit && aHitter == Party::None && !aGuest && aPlayer)
        return Route::AskOwner;
    return Route::Mirror;
}

[[nodiscard]] constexpr Route Of(Party aHittee, Party aHitter, Source aSource, bool aGuest = false) noexcept
{
    if (aHittee == Party::LocalPlayer || aHittee == Party::Local)
        return OnOwned(aHittee == Party::LocalPlayer, aHitter, aSource, aGuest);
    return OnCopy(aHittee == Party::OtherPlayer, aHitter, aSource, aGuest);
}
} // namespace HitRules
