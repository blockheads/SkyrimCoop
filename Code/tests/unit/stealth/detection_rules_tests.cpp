#include <catch2/catch.hpp>
#include <limits>
#include <stealth/rules/Detection.h>
using namespace Coop;

TEST_CASE("Only simulated NPCs can detect a player and a copy's pass still installs", "[DetectionRules]")
{
    const DetectionPass seen{50, true, true, 1};
    CHECK(InstallPass(HideDetection(true, false, true, true), seen) == DetectionPass{});
    CHECK(InstallPass(HideDetection(true, false, true, false), seen) == seen);
    CHECK(HideDetection(true, false, true, true));
    CHECK(HideDetection(true, true, true, false));
    CHECK(HideDetection(false, true, true, false));
    CHECK_FALSE(HideDetection(true, false, true, false));
    CHECK_FALSE(HideDetection(false, false, true, true));
    CHECK_FALSE(HideDetection(true, true, false, false));
}

TEST_CASE("Meter exclusions leave the individual striker's detection intact", "[DetectionRules][stealth]")
{
    const ActorLife npc{SubjectId{1}, LifeId{1}};
    for (const auto& witness : {Witness{npc, 50, true, false, true}, Witness{npc, 50, true, false, false, true},
                                Witness{npc, 50, true, false, false, false, true}})
    {
        const auto eye = ReadEye({}, {{witness}});
        CHECK(eye.Level == EyeReading::kUnseen);
        CHECK(eye.Seeing == 0);
        CHECK(StrikeDetection(&eye, npc) > 0);
    }
    CHECK(ReadEye({}, {{{npc, 50, true, true}}}) == EyeReading{});
}

TEST_CASE("A private update preserves eye, skill use and individual detection changes", "[DetectionRules][stealth]")
{
    const EyeReading seen{31, 1};
    CHECK_FALSE(EyeChanged(seen, seen));
    CHECK_FALSE(EyeChanged(seen, {34, 3, 100.4f}));
    CHECK(EyeChanged(seen, {36, 1}));
    CHECK(EyeChanged({2, 1}, {-1, 1}));
    CHECK(EyeChanged({-1, 1}, {0, 1}));
    CHECK(EyeChanged({EyeReading::kUnseen, 1}, {-999, 1}));
    CHECK_FALSE(EyeChanged({-4, 1}, {-1, 1}));
    CHECK(EyeChanged(seen, {31, 0}));
    CHECK(EyeChanged(seen, {31, 1, 99.f}));
    CHECK(EyeChanged(seen, {31, 1, 100.f, {}, {{SubjectId{3}, LifeId{1}}}}));
    CHECK(EyeChanged({INT32_MIN}, {INT32_MAX}));
}

TEST_CASE("Only the local player's NPC blow bypasses combat membership for its own detection", "[DetectionRules]")
{
    CHECK(CheckStrike(false, true, true) == StrikeCheck::Vanilla);
    CHECK(CheckStrike(true, false, true) == StrikeCheck::Vanilla);
    CHECK(CheckStrike(true, true, false) == StrikeCheck::AskVictim);
    CHECK(CheckStrike(true, true, true) == StrikeCheck::HostReading);
}

TEST_CASE("A witness awaiting registration blocks only its own sneak bonus", "[stealth][DetectionRules]")
{
    const ActorLife guard{SubjectId{0x123}, LifeId{2}};
    const ActorLife wolf{SubjectId{0x80000000ff000123ULL}, LifeId{3}};
    const auto seen = ReadEye({}, {{{.level = 8, .form = 0x123}, {.level = 8, .form = 0xff000123}}});
    CHECK(StrikeDetection(&seen, guard) > 0);
    CHECK(StrikeDetection(&seen, wolf) > 0);
    CHECK(StrikeDetection(&seen, {SubjectId{42}, LifeId{1}}) <= 0);
    CHECK(StrikeDetection(&seen, {}) > 0);
    CHECK(StrikeDetection(nullptr, guard) > 0);
    const auto bound = ReadEye({}, {{{guard, 8}, {wolf, -30}}});
    CHECK(EyeChanged(seen, bound));
    CHECK(StrikeDetection(&bound, wolf) <= 0);
    CHECK(StrikeDetection(&bound, {guard.actor, LifeId{4}}) <= 0);
}
