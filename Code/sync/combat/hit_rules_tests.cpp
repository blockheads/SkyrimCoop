// HookDamageActor's rule (docs/re/systems/combat-damage.md): the owner applies a hit, our player's hit on another game's
// actor is a request to its owner, and friendly fire reaches another player like any NPC's hit.
#include <catch2/catch.hpp>

#include <combat/HitRules.h>

using namespace HitRules;
using enum Party;

using enum Source;

TEST_CASE("Our player's hit on another player's copy asks that player's game", "[HitRules]")
{
    CHECK(Of(OtherPlayer, LocalPlayer, Hit) == Route::AskOwner);
    CHECK(Of(Copy, LocalPlayer, Hit) == Route::AskOwner);
    // Not a hit: a reflection off the copy (the attacker's game reflects onto its own player).
    CHECK(Of(OtherPlayer, LocalPlayer, Other) == Route::Mirror);
}

TEST_CASE("Another player's hit on our actor is its game's; what is not a hit lands here", "[HitRules]")
{
    // Its replayed swing or arrow, its relaunched spell's explosion, queued or not: that player's game asked us.
    CHECK(Of(LocalPlayer, OtherPlayer, Hit) == Route::Drop);
    CHECK(Of(Local, OtherPlayer, Hit) == Route::Drop);
    // Its spell's effect, applied here when asked; damage our player's swing reflects off it.
    CHECK(Of(LocalPlayer, OtherPlayer, Other) == Route::Apply);
    CHECK(Of(Local, OtherPlayer, Other) == Route::Apply);
    // An NPC copy's swing on our player is this game's to apply.
    CHECK(Of(LocalPlayer, Copy, Hit) == Route::Apply);
}

TEST_CASE("Hits between others' actors are their games' to decide", "[HitRules]")
{
    CHECK(Of(OtherPlayer, OtherPlayer, Hit) == Route::Mirror);
    CHECK(Of(OtherPlayer, Copy, Hit) == Route::Mirror);
    CHECK(Of(Copy, OtherPlayer, Other) == Route::Mirror);
    CHECK(Of(Copy, None, Other) == Route::Mirror);
}

TEST_CASE("Our own actors take what the world does to them", "[HitRules]")
{
    CHECK(Of(LocalPlayer, Copy, Hit) == Route::Apply);
    CHECK(Of(LocalPlayer, None, Other) == Route::Apply);
    CHECK(Of(Local, LocalPlayer, Hit) == Route::Apply);
    CHECK(Of(Local, Copy, Hit) == Route::Apply);
}

TEST_CASE("The host's world hit on another player's copy (an object's projectile) asks that player's game", "[HitRules]")
{
    CHECK(Of(OtherPlayer, None, WorldHit) == Route::AskOwner);
    CHECK(Of(OtherPlayer, None, Other) == Route::Mirror); // a copy's own fall
    CHECK(Of(Copy, None, WorldHit) == Route::Mirror);
    CHECK(Of(LocalPlayer, None, WorldHit) == Route::Apply);
    // A guest's own copy of the world's hit on its player (its relaunch of a catapult's shot): the host's verdict counts.
    CHECK(Of(LocalPlayer, None, WorldHit, true) == Route::Drop);
    CHECK(Of(LocalPlayer, None, Other, true) == Route::Apply); // its own fall
    CHECK(Of(Local, None, WorldHit, true) == Route::Apply);
}

TEST_CASE("Each side's rows, as the engine's hooks ask them", "[HitRules]")
{
    CHECK(Of(LocalPlayer, None, WorldHit, true) == Route::Drop);
    CHECK(Of(Local, None, WorldHit, true) == Route::Apply);
    CHECK(Of(LocalPlayer, OtherPlayer, Hit, false) == Route::Drop);
    CHECK(Of(OtherPlayer, None, WorldHit, false) == Route::AskOwner);
    CHECK(Of(Copy, None, WorldHit, false) == Route::Mirror);
    CHECK(Of(Copy, LocalPlayer, Hit, true) == Route::AskOwner);
    CHECK(Of(OtherPlayer, OtherPlayer, Hit, false) == Route::Mirror);
}

// The engine asks these rows apart (Copy/Hits.cpp, WorldHits, the owned DoDamage): together they are Of, for every case.
TEST_CASE("Of's rows, split as the engine's hooks ask them, lose none", "[HitRules]")
{
    for (const Party cHitter : {None, LocalPlayer, OtherPlayer, Local, Copy})
        for (const Source cSource : {Other, Hit, WorldHit})
            for (const bool cGuest : {false, true})
            {
                CAPTURE(cHitter, cSource, cGuest);
                for (const Party cOwned : {LocalPlayer, Local})
                {
                    const bool cDropped = CopysHitDropped(cHitter, cSource) || GuestsWorldHitDropped(cOwned, cHitter, cSource, cGuest);
                    CHECK(Of(cOwned, cHitter, cSource, cGuest) == (cDropped ? Route::Drop : Route::Apply));
                }
                // A copy's own answer never applies or drops: it asks its owner or leaves it.
                for (const Party cCopy : {OtherPlayer, Copy})
                {
                    const Route cRoute = Of(cCopy, cHitter, cSource, cGuest);
                    CHECK((cRoute == Route::AskOwner || cRoute == Route::Mirror));
                }
            }
    // A copy as the hitter drops only another player's hit; an NPC copy's swing lands here.
    CHECK(CopysHitDropped(OtherPlayer, Hit));
    CHECK_FALSE(CopysHitDropped(Copy, Hit));
    CHECK_FALSE(CopysHitDropped(OtherPlayer, WorldHit));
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
