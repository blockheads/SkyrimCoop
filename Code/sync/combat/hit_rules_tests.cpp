// DoDamage's rule (docs/re/systems/combat-damage.md): the owner applies a hit, our player's hit on another game's actor
// is a request to its owner, and friendly fire reaches another player like any NPC's hit.
#include <catch2/catch.hpp>

#include <combat/HitRules.h>

using namespace HitRules;
using enum Party;

using enum Source;

namespace
{
// Our actor's drops, both hooks' together: false applies the hit here.
constexpr bool Dropped(Party aOwned, Party aHitter, Source aSource, bool aGuest = false) noexcept
{
    return CopysHitDropped(aHitter, aSource) || GuestsWorldHitDropped(aOwned, aHitter, aSource, aGuest);
}
} // namespace

TEST_CASE("Our player's hit on another player's copy asks that player's game", "[HitRules]")
{
    CHECK(AsksOwner(OtherPlayer, LocalPlayer, Hit, false));
    CHECK(AsksOwner(Copy, LocalPlayer, Hit, false));
    CHECK(AsksOwner(Copy, LocalPlayer, Hit, true));
    // Not a hit: a reflection off the copy (the attacker's game reflects onto its own player).
    CHECK_FALSE(AsksOwner(OtherPlayer, LocalPlayer, Other, false));
}

TEST_CASE("Another player's hit on our actor is its game's; what is not a hit lands here", "[HitRules]")
{
    // Its replayed swing or arrow, its relaunched spell's explosion, queued or not: that player's game asked us.
    CHECK(Dropped(LocalPlayer, OtherPlayer, Hit));
    CHECK(Dropped(Local, OtherPlayer, Hit));
    // Its spell's effect, applied here when asked; damage our player's swing reflects off it.
    CHECK_FALSE(Dropped(LocalPlayer, OtherPlayer, Other));
    CHECK_FALSE(Dropped(Local, OtherPlayer, Other));
    // An NPC copy's swing on our player is this game's to apply.
    CHECK_FALSE(Dropped(LocalPlayer, Copy, Hit));
    CHECK_FALSE(CopysHitDropped(Copy, Hit));
    CHECK_FALSE(CopysHitDropped(OtherPlayer, WorldHit));
}

TEST_CASE("Hits between others' actors are their games' to decide", "[HitRules]")
{
    CHECK_FALSE(AsksOwner(OtherPlayer, OtherPlayer, Hit, false));
    CHECK_FALSE(AsksOwner(OtherPlayer, Copy, Hit, false));
    CHECK_FALSE(AsksOwner(Copy, OtherPlayer, Other, false));
    CHECK_FALSE(AsksOwner(Copy, None, Other, false));
}

TEST_CASE("Our own actors take what the world does to them", "[HitRules]")
{
    CHECK_FALSE(Dropped(LocalPlayer, Copy, Hit));
    CHECK_FALSE(Dropped(LocalPlayer, None, Other));
    CHECK_FALSE(Dropped(Local, LocalPlayer, Hit));
    CHECK_FALSE(Dropped(Local, Copy, Hit));
}

TEST_CASE("The host's world hit on another player's copy (an object's projectile) asks that player's game", "[HitRules]")
{
    CHECK(AsksOwner(OtherPlayer, None, WorldHit, false));
    CHECK_FALSE(AsksOwner(OtherPlayer, None, Other, false)); // a copy's own fall
    CHECK_FALSE(AsksOwner(Copy, None, WorldHit, false));
    CHECK_FALSE(AsksOwner(OtherPlayer, None, WorldHit, true)); // a guest's own copy of it
    CHECK_FALSE(Dropped(LocalPlayer, None, WorldHit));
    // A guest's own copy of the world's hit on its player (its relaunch of a catapult's shot): the host's verdict counts.
    CHECK(Dropped(LocalPlayer, None, WorldHit, true));
    CHECK_FALSE(Dropped(LocalPlayer, None, Other, true)); // its own fall
    CHECK_FALSE(Dropped(Local, None, WorldHit, true));
}

TEST_CASE("An object's impact is judged in the hit actor's own game, not on another player's copy", "[HitRules]")
{
    using enum HitRules::Party;
    CHECK(HitRules::JudgesImpact(LocalPlayer));
    CHECK(HitRules::JudgesImpact(Local));
    CHECK_FALSE(HitRules::JudgesImpact(OtherPlayer)); // the host's followed rocks struck a copy 7 times in 90 ms
}

TEST_CASE("Players on one horse pass through each other; a horse apart, or an NPC, does not", "[HitRules]")
{
    constexpr uint32_t kHorse = 0x109E3D;
    CHECK(RideTogether(OtherPlayer, LocalPlayer, kHorse, kHorse));
    CHECK(RideTogether(LocalPlayer, OtherPlayer, kHorse, kHorse));
    CHECK_FALSE(RideTogether(OtherPlayer, LocalPlayer, kHorse, kHorse + 1));
    CHECK_FALSE(RideTogether(OtherPlayer, LocalPlayer, 0, 0)); // both on foot
    CHECK_FALSE(RideTogether(OtherPlayer, LocalPlayer, kHorse, 0));
    CHECK_FALSE(RideTogether(Copy, LocalPlayer, kHorse, kHorse)); // an NPC riding along is fair game
    CHECK_FALSE(RideTogether(LocalPlayer, Local, kHorse, kHorse));
}
