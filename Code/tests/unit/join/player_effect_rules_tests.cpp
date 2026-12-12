// Timed effect carry filter (sync/join/PlayerEffectRules.h): skips summons and non-self delivery types.
#include <catch2/catch.hpp>

#include <join/PlayerEffectRules.h>

TEST_CASE("Only self-targeted fire-and-forget timed effects carry across loads", "[join][magic]")
{
    CHECK(PlayerEffectRules::ShouldCarryTimedEffect(0, 1, 0));       // blessing / fortify on self
    CHECK_FALSE(PlayerEffectRules::ShouldCarryTimedEffect(18, 1, 4)); // Conjure Familiar
    CHECK_FALSE(PlayerEffectRules::ShouldCarryTimedEffect(0, 1, 4));  // TargetLocation
    CHECK_FALSE(PlayerEffectRules::ShouldCarryTimedEffect(0, 1, 2));  // Aimed
    CHECK_FALSE(PlayerEffectRules::ShouldCarryTimedEffect(0, 2, 0));  // Concentration
}

TEST_CASE("CastAndFinishIfStuck finishes only when the caster stays active after an immediate cast", "[join][magic]")
{
    bool stuck = true;
    int finishes = 0;
    PlayerEffectRules::CastAndFinishIfStuck([] {}, [&] { return stuck; }, [&] { ++finishes; });
    CHECK(finishes == 1);

    stuck = false;
    PlayerEffectRules::CastAndFinishIfStuck([] {}, [&] { return stuck; }, [&] { ++finishes; });
    CHECK(finishes == 1);
}
