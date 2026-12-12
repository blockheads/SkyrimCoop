#include <Wire/Archive.h>
#include <catch2/catch.hpp>
#include <join/rules/Personal.h>
#include <join/rules/Sheet.h>
#include <limits>
#include <string>

using namespace Coop;
using namespace std::string_literals;

TEST_CASE("Arrival clears inherited spells and voice before equipping the character's held magic",
          "[join][records][own-state]")
{
    constexpr uint32_t blessing = 0xfb99a, healing = 0x12fcd, shout = 0x13e07, power = 0xfe013804;
    PersonalState player;
    player.rightSpell = healing;
    const auto plan = Personal::Plan(player, {}, {blessing, 0, shout});
    REQUIRE(plan);
    CHECK(plan->selections == std::vector<Personal::Selection>{{0, 0}, {2, 0}, {1, healing}});
    player.voice = power;
    const auto change = Personal::Plan(player, {}, {0, healing, shout});
    REQUIRE(change);
    CHECK(change->selections == std::vector<Personal::Selection>{{2, 0}, {2, power}});
    const auto same = Personal::Plan(player, {}, {0, healing, power});
    REQUIRE(same);
    CHECK(same->selections.empty());
}

TEST_CASE("A favorite follows the exact restored stack even when a plain stack shares its base",
          "[join][records][own-state]")
{
    const StackKey plain{ItemId{0x12eb7}};
    auto named = plain;
    named.name = "Oath";
    named.wornLeft = true;
    named.charge = 18;
    named.effects.push_back({ItemId{0xfe001800}, 28});
    auto missing = named;
    missing.charge = 17;
    PersonalState player;
    player.favorites = {{missing, 2}, {named, 7}, {plain, -1}};
    const auto plan = Personal::Plan(player, {{plain, 3}, {named, 1}, {missing, 0}}, {});
    REQUIRE(plan);
    CHECK(plan->favorites == std::vector<Favorite>{{named, 7}, {plain, -1}});
    const auto onlyPlain = Personal::Plan(player, {{plain, 1}}, {});
    REQUIRE(onlyPlain);
    CHECK(onlyPlain->favorites == std::vector<Favorite>{{plain, -1}});
}

TEST_CASE("Private counter keys travel by plugin form and values must be finite", "[join][globals]")
{
    PersonalState player;
    player.counters.emplace(0xfe001822, 5.f);
    REQUIRE(Personal::Valid(player));
    player.counters[0x38] = 8.f;
    CHECK_FALSE(Personal::Valid(player));
    player.counters.erase(0x38);
    player.counters[0xff001822] = 8.f;
    CHECK_FALSE(Personal::Valid(player));
    player.counters.clear();
    player.counters[0xed06d] = std::numeric_limits<float>::infinity();
    CHECK_FALSE(Personal::Valid(player));
}

TEST_CASE("A full personal counter set round trips and one extra entry fails at the wire boundary", "[join][globals]")
{
    PersonalState player;
    for (uint32_t id = 1; id <= 256; ++id)
        player.counters.emplace(0xfe001000 + id, 0.f);
    PersonalState received;
    REQUIRE(Personal::Valid(player));
    REQUIRE(Wire::FromBytes(Wire::ToBytes(player), received));
    CHECK(received == player);

    player.counters.emplace(0xfe003000, 1.f);
    CHECK_FALSE(Personal::Valid(player));
    CHECK_FALSE(Wire::FromBytes(Wire::ToBytes(player), received));
    CHECK(received.counters.empty());
}

TEST_CASE("A malformed global prevents a personal restore before any native changes", "[join][records][own-state]")
{
    PersonalState player;
    player.globals = {{kMiscStats, "\x01\0\0\0\x04\0Days\0\x05\0\0\0"s},
                      {kMagicFavorites, "\x04\xcd\x2f\x01\0\x04\0\0\0\0"s},
                      {kPlayerControls, std::string(6, '\0')}};
    REQUIRE(Personal::Valid(player));
    SECTION("A name that cannot fit the loader's buffer")
    {
        player.globals[kMiscStats] = "\x01\0\0\0\0\x04"s + std::string(1024 + 5, 'a');
    }
    SECTION("A truncated hotkey")
    {
        player.globals[kMagicFavorites].pop_back();
    }
    SECTION("A created form")
    {
        player.globals[kMagicFavorites] = "\x04\x01\0\0\xff\0"s;
    }
    SECTION("An invalid count width")
    {
        player.globals[kMagicFavorites] = "\x03\0"s;
    }
    SECTION("An oversized player controls block")
    {
        player.globals[kPlayerControls] += 'x';
    }
    SECTION("Menu controls belong to the world")
    {
        player.globals.clear();
        player.globals[113] = "\0"s;
    }
    CHECK_FALSE(Personal::Plan(player, {}, {}));
}

TEST_CASE("Only safe running effects may travel and an instant cast finishes only its own spell",
          "[join][records][own-state][magic]")
{
    CHECK(Personal::Running(0, 1, false));
    CHECK_FALSE(Personal::Running(0, 0, false));
    CHECK_FALSE(Personal::Running(1, 1, false));
    CHECK_FALSE(Personal::Running(0, 1, true));
    CHECK_FALSE(Personal::Running(-1, 1, false));
    CHECK_FALSE(Personal::Running(1, std::numeric_limits<float>::infinity(), false));
    CHECK(Personal::CanCarry(0, 1, 0));
    for (const auto type : {1u, 17u, 18u, 22u, 36u, 37u, 46u})
        CHECK_FALSE(Personal::CanCarry(type, 1, 0));
    CHECK_FALSE(Personal::CanCarry(0, 1, 1));
    CHECK_FALSE(Personal::CanCarry(0, 1, 3));
    CHECK(Personal::CanCarry(34, 1, 0));
    CHECK_FALSE(Personal::CanCarry(0, 2, 0));
    CHECK_FALSE(Personal::CanCarry(0, 1, 2));
    CHECK_FALSE(Personal::CanCarry(0, 1, 4));
    CHECK(Personal::FinishCast(44, 44));
    CHECK_FALSE(Personal::FinishCast(44, 0));
    CHECK_FALSE(Personal::FinishCast(44, 45));
}

TEST_CASE("Only played time ages a record and each recast restores exactly the remaining effect indices",
          "[join][records][own-state][magic]")
{
    PersonalState player;
    player.effects = {{31, 2, 10, 80}, {12, 1, 1, 90}, {31, 1, 20, 90}, {31, 0, 1, 61}};
    player.cooldowns = {{21, 60}, {22, 100}};
    player.training = 3;
    CHECK(Personal::Advance(player, 0) == player);
    CHECK(Personal::Advance(player, -1) == player);
    const auto saved = Personal::Advance(player, 60);
    CHECK(player.effects.size() == 4);
    CHECK(saved.effects.size() == 3);
    CHECK(saved.training == 3);
    CHECK(saved.cooldowns == std::map<uint32_t, float>{{22, 40}});
    const auto plan = Personal::Plan(saved, {}, {});
    REQUIRE(plan);
    CHECK(plan->casts == std::vector<uint32_t>{31, 12});
    CHECK(Personal::Resume(plan->elapsed.at(31), 2, 90) == 70.f);
    CHECK(Personal::Resume(plan->elapsed.at(31), 1, 90) == 80.f);
    CHECK(Personal::Resume(plan->elapsed.at(12), 1, 90) == 61.f);
    CHECK_FALSE(Personal::Resume(plan->elapsed.at(31), 0, 90));
    CHECK_FALSE(Personal::Resume(plan->elapsed.at(12), 2, 90));
    CHECK_FALSE(Personal::Resume(plan->elapsed.at(12), 1, 60));
}

TEST_CASE("Damage is a difference from the modifiers after recasting and an unchanged view stays put",
          "[join][records][own-state]")
{
    PersonalState player;
    player.damage = {-40, -12.5f, 0};
    const auto change = Personal::AfterEffects(player, {-10, -12.5f, -3}, true);
    REQUIRE(change);
    CHECK(change->damage == std::array{-30.f, 0.f, 3.f});
    CHECK(change->firstPerson == false);
    const auto same = Personal::AfterEffects(player, player.damage, false);
    REQUIRE(same);
    CHECK_FALSE(same->firstPerson);
    CHECK_FALSE(Personal::AfterEffects(player, {0, std::numeric_limits<float>::quiet_NaN(), 0}, false));
}

TEST_CASE("Malformed personal values cannot become native commands", "[join][records][own-state]")
{
    PersonalState player;
    constexpr uint32_t temporary = 0xff001234;
    SECTION("Temporary effect")
    {
        player.effects.push_back({temporary, 0, 1, 2});
    }
    SECTION("Unknown effect index")
    {
        player.effects.push_back({21, UINT8_MAX, 1, 2});
    }
    SECTION("Expired effect")
    {
        player.effects.push_back({21, 0, 2, 2});
    }
    SECTION("Temporary power")
    {
        player.cooldowns[temporary] = 20;
    }
    SECTION("Invalid cooldown")
    {
        player.cooldowns[21] = std::numeric_limits<float>::quiet_NaN();
    }
    SECTION("Temporary hand")
    {
        player.leftSpell = temporary;
    }
    SECTION("Temporary voice")
    {
        player.voice = temporary;
    }
    SECTION("Invalid damage")
    {
        player.damage[0] = 1;
    }
    SECTION("Invalid key")
    {
        player.favorites.push_back({StackKey{kGold}, 8});
    }
    SECTION("Oversized base")
    {
        player.favorites.push_back({StackKey{ItemId{1ull << 32}}, -1});
    }
    SECTION("Temporary owner")
    {
        StackKey named{kGold};
        named.owner = ItemId{temporary};
        player.favorites.push_back({named, -1});
    }
    CHECK_FALSE(Personal::Plan(player, {}, {}));
}

TEST_CASE("A brewed effect and one that just ended leave the rest of a playable sheet intact",
          "[join][records][own-state]")
{
    PersonalState seen;
    seen.effects = {{0xff000bdd, 0, 10, 20}, {21, 1, 20, 20}, {0xfe021abc, 0, 3, 60}};
    seen.cooldowns = {{0xff000abc, 10}, {42, 80}};
    seen.favorites = {{StackKey{ItemId{0xff000abc}}, 3}, {StackKey{kGold}, -1}};
    seen.leftSpell = 0xff000abc;
    seen.rightSpell = 0x12fcd;
    seen.voice = 0x13e07;
    CHECK_FALSE(Personal::Valid(seen));
    const auto captured = Personal::Capture(seen);
    REQUIRE(captured);
    CHECK(captured->effects == std::vector<TimedEffect>{{0xfe021abc, 0, 3, 60}});
    CHECK(captured->cooldowns == std::map<uint32_t, float>{{42, 80}});
    CHECK(captured->favorites == std::vector<Favorite>{{StackKey{kGold}, -1}});
    CHECK(captured->leftSpell == 0);
    CHECK(captured->rightSpell == seen.rightSpell);
    CHECK(captured->voice == seen.voice);
    CharacterSheet sheet;
    sheet.name = "Dara";
    sheet.base = "base";
    sheet.personal = *captured;
    CHECK(ValidSheet(sheet));

    seen.damage[0] = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(Personal::Capture(seen));
}

TEST_CASE("Hunger travels as played days and only the first three stages rearm the vampire timer",
          "[vampirism][system-quests][req:party/each-players-own:R9]")
{
    const auto hungry = Personal::Hunger(2, 0x13745, 80.f, 78.75f);
    REQUIRE(hungry);
    CHECK(hungry->days == 1.25f);
    CHECK(hungry->cureRace == 0x13745);
    const auto back = Personal::Feeding(*hungry, 1.f);
    CHECK(back.last == -0.25f);
    CHECK(back.interval == 12.f);
    CHECK(Personal::Feeding({3, 0, 2}, 16).interval == 12.f);
    CHECK(Personal::Feeding({4, 0, 3}, 16).interval == 0);
    CHECK(Personal::Feeding({}, 16).interval == 0);
    CHECK(Personal::Hunger(0, 0x13745, 80.f, 1.f) == VampireState{});
    CHECK_FALSE(Personal::Hunger(5, 0, 80.f, 0.f));
    CHECK_FALSE(Personal::Hunger(1, 0xff000123, 80.f, 70.f));
    PersonalState invalid;
    invalid.vampire = {1, 0, std::numeric_limits<float>::infinity()};
    CHECK_FALSE(Personal::Valid(invalid));
    invalid.vampire = {0, 0, 2};
    CHECK_FALSE(Personal::Valid(invalid));
}
