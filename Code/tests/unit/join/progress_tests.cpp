#include <catch2/catch.hpp>
#include <join/rules/Progress.h>

using namespace Coop;

TEST_CASE("A burst of progress events needs one read and a busy read leaves it pending",
          "[join][progress][req:features/session:R2]")
{
    const CharacterSheet reported;
    uint64_t handled = 7;
    CHECK_FALSE(ProgressDue(handled, 7));

    constexpr uint64_t sampled = 10;
    REQUIRE(ProgressDue(handled, sampled));
    CHECK(DecideProgress(&reported, std::nullopt) == ProgressStep::Retry);
    const std::optional<CharacterSheet> read{reported};
    CHECK(DecideProgress(nullptr, read) == ProgressStep::Report);
    REQUIRE(DecideProgress(&reported, read) == ProgressStep::Unchanged);
    handled = sampled;
    CHECK_FALSE(ProgressDue(handled, sampled));
    CHECK(ProgressDue(handled, 11)); // Another event arrived during the read.
}

TEST_CASE("A change since the last successful report requests a single complete sheet",
          "[join][progress][req:features/session:R2]")
{
    CharacterSheet reported;
    reported.base = "abc";
    reported.spells = {10};
    reported.perks = {{23, 1}};
    reported.personal.globals[kMagicFavorites] = "ab";
    std::optional<CharacterSheet> read{reported};
    SECTION("Base change of the same size")
    {
        read->base.back() = 'd';
    }
    SECTION("Race menu tint")
    {
        read->tints.emplace_back().Alpha = 1;
    }
    SECTION("Level")
    {
        ++read->level;
    }
    SECTION("Skill increase")
    {
        ++read->skills[8].level;
    }
    SECTION("Legendary reset")
    {
        ++read->skills[8].legendary;
    }
    SECTION("Partial skill experience at a menu close")
    {
        ++read->skills[8].experience;
    }
    SECTION("Perk rank")
    {
        ++read->perks.at(23);
    }
    SECTION("Spell swap")
    {
        read->spells = {11};
    }
    SECTION("Dragon soul")
    {
        read->values[133] = 1;
    }
    SECTION("Word unlocked")
    {
        read->words = {42};
    }
    SECTION("Training")
    {
        ++read->personal.training;
    }
    SECTION("Magic favorite replaced")
    {
        read->personal.globals[kMagicFavorites] = "ac";
    }
    SECTION("Crafting discovery")
    {
        read->ingredients[8] = {1, 2};
    }

    CHECK(DecideProgress(&reported, read) == ProgressStep::Report);
    reported = *read;
    CHECK(DecideProgress(&reported, read) == ProgressStep::Unchanged);
}

TEST_CASE("Save and exit capture personal state even without a progress event",
          "[join][progress][req:features/session:R2]")
{
    CharacterSheet reported;
    reported.personal.effects = {{18, 0, 1, 30}};
    reported.personal.cooldowns = {{25, 20}};
    std::optional<CharacterSheet> read{reported};
    SECTION("Elapsed effect")
    {
        ++read->personal.effects.front().elapsed;
    }
    SECTION("Power ready")
    {
        read->personal.cooldowns.clear();
    }
    SECTION("Health changed")
    {
        read->personal.damage[0] = -12;
    }
    SECTION("Selected magic")
    {
        read->personal.leftSpell = 33;
        read->personal.rightSpell = 34;
        read->personal.voice = 35;
    }
    SECTION("Camera")
    {
        read->personal.firstPerson = true;
    }

    CHECK_FALSE(ProgressDue(7, 7));
    CHECK(DecideProgress(&reported, read) == ProgressStep::Unchanged);
    for (const auto boundary : {ProgressBoundary::Save, ProgressBoundary::Exit})
    {
        REQUIRE(ProgressDue(7, 7, boundary));
        CHECK(DecideProgress(&reported, std::nullopt, boundary) == ProgressStep::Retry);
        CHECK(DecideProgress(&reported, read, boundary) == ProgressStep::Report);
        CHECK(DecideProgress(&*read, read, boundary) == ProgressStep::Unchanged);
    }
}
