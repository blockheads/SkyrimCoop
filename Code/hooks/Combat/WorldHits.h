#pragma once

#include <ScopedSet.h>
#include <combat/HitRules.h>

// The hit (ProcessHit 38586) on this thread: an actor's, the world's (no actor aggressor: an object's projectile, a
// causeless explosion), or none.
namespace WorldHits
{
// What the damage on this thread comes from (its DoDamage 37335 runs inside 38586): a hit, the world's hit (on another
// player's copy the host's verdict for that player's game, on a guest's own player its copy of it), or no hit at all
// (an effect's value, a reflection, a fall). HitRules::AsksOwner, GuestsWorldHitDropped.
[[nodiscard]] HitRules::Source Current() noexcept;

// Hits made in its scope are this game's own to judge (the host's relayed trap hit, its player's impact), marked in the
// hit itself (HitData::kJudgedHere), which ProcessHit's queue copies.
struct JudgedHere
{
    JudgedHere() noexcept;

private:
    ScopedSet<bool> m_set;
};
} // namespace WorldHits
