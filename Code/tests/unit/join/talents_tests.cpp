#include <array>
#include <catch2/catch.hpp>
#include <join/rules/Sheet.h>
#include <join/rules/Talents.h>
#include <limits>
#include <map>
#include <string>
#include <vector>

using namespace Coop;

TEST_CASE("Arrival changes perk ranks in place and touches each added spell once", "[join][talents][perks]")
{
    CharacterSheet current, selected;
    current.perks = {{1, 1}, {2, 3}, {3, 2}, {4, 1}};
    selected.perks = {{2, 1}, {3, 2}, {4, 3}, {0xfe123456, 1}};
    current.spells = {10, 7, 5, 7};
    selected.spells = {5, 11, 11, 0xfe987654};

    const auto changes = DecideTalents(current, selected, {});
    CHECK(changes.removePerks == std::vector<uint32_t>{1});
    CHECK(changes.setPerks == std::map<uint32_t, uint8_t>{{2, 1}, {4, 3}, {0xfe123456, 1}});
    CHECK(changes.removeSpells == std::vector<uint32_t>{7, 10});
    CHECK(changes.addSpells == std::vector<uint32_t>{11, 0xfe987654});

    const auto again = DecideTalents(selected, selected, {});
    CHECK(again.removePerks.empty());
    CHECK(again.setPerks.empty());
    CHECK(again.removeSpells.empty());
    CHECK(again.addSpells.empty());
}

TEST_CASE("Party shouts survive a base change and only the selected player's words stay unlocked",
          "[join][talents][dragonborn]")
{
    constexpr std::array party{40u, 20u, 30u, 20u};
    constexpr std::array base{50u, 30u};
    CHECK(MissingShouts(party, base) == std::vector<uint32_t>{20, 40});
    CHECK(MissingShouts(base, base).empty());
    CHECK(MissingShouts({}, base).empty());

    CharacterSheet current, selected;
    // The carried character bought word 12 elsewhere. The party knows only 11, 13 and 14.
    constexpr std::array learned{11u, 13u, 14u};
    current.words = {14, 11, 14};
    selected.words = {11, 12, 13, 13};
    const auto changes = DecideTalents(current, selected, learned);
    CHECK(changes.lockWords == std::vector<uint32_t>{14});
    CHECK(changes.unlockWords == std::vector<uint32_t>{13});
    CHECK(DecideTalents(current, {}, learned).lockWords == std::vector<uint32_t>{11, 14});
    CHECK(DecideTalents({}, selected, {}).unlockWords.empty());
    CHECK(DecideTalents(selected, selected, learned).lockWords == std::vector<uint32_t>{12});
    CHECK(DecideTalents(selected, selected, learned).unlockWords.empty());
}

TEST_CASE("Arrival replaces discoveries and use counts without rewriting shared knowledge",
          "[join][talents][knowledge]")
{
    CharacterSheet current, selected;
    current.ingredients = {{1, {1, 2}}, {2, {3, 4}}, {3, {5, 6}}, {4, {7, 8}}};
    selected.ingredients = {{2, {3, 5}}, {3, {4, 6}}, {4, {7, 8}}, {5, {0, 2}}, {6, {15, 0}}};
    current.enchantments = {22, 21, 22};
    selected.enchantments = {23, 21, 23};

    const auto changes = DecideKnowledge(current, selected);
    CHECK(changes.ingredients ==
          std::map<uint32_t, IngredientKnowledge>{{1, {}}, {2, {3, 5}}, {3, {4, 6}}, {5, {0, 2}}, {6, {15, 0}}});
    CHECK(changes.forgetEnchantments == std::vector<uint32_t>{22});
    CHECK(changes.learnEnchantments == std::vector<uint32_t>{23});

    const auto empty = DecideKnowledge(current, {});
    CHECK(empty.ingredients.size() == current.ingredients.size());
    CHECK(empty.ingredients.at(2) == IngredientKnowledge{});
    CHECK(empty.forgetEnchantments == std::vector<uint32_t>{21, 22});
    const auto again = DecideKnowledge(selected, selected);
    CHECK(again.ingredients.empty());
    CHECK(again.forgetEnchantments.empty());
    CHECK(again.learnEnchantments.empty());
}

namespace
{
CharacterSheet CompleteSheet()
{
    CharacterSheet sheet;
    sheet.name = "Runa";
    sheet.base = "checked separately by FormState";
    sheet.level = 12;
    sheet.skills[17] = {45, 50, 120, 2};
    for (uint8_t skill = 6; skill <= 23; ++skill)
        sheet.values[skill] = 15;
    sheet.permanent = {{24, 110}, {25, 120}, {26, 100}, {32, 325}};
    sheet.values.insert(sheet.permanent.begin(), sheet.permanent.end());
    sheet.values[133] = 3;
    sheet.perks[0xfe123456] = 1;
    sheet.ingredients[12] = {15, 1};
    return sheet;
}
} // namespace

TEST_CASE("Local capture drops nonportable forms and never publishes a malformed sheet", "[join][talents][records]")
{
    auto sheet = CompleteSheet();
    sheet.spells = {0, 0xff000034, 0xfe123abc, 53};
    sheet.words = {31, 0xff000001};
    sheet.perks[0xff000002] = 3;
    sheet.ingredients[0xff000003] = {1, 4};
    sheet.enchantments = {0xff000004, 64};
    CHECK_FALSE(CanApplyTalents(sheet));
    const auto captured = CaptureTalents(sheet);
    REQUIRE(captured);
    CHECK(ValidSheet(*captured));
    CHECK(CanApplyTalents(*captured));
    CHECK(captured->spells == std::vector<uint32_t>{0xfe123abc, 53});
    CHECK(captured->words == std::vector<uint32_t>{31});
    CHECK(captured->perks == CompleteSheet().perks);
    CHECK(captured->ingredients == CompleteSheet().ingredients);
    CHECK(captured->enchantments == std::vector<uint32_t>{64});
    CHECK(captured->skills == sheet.skills);
    CHECK(captured->values.at(133) == 3);

    SECTION("Invalid skill progress")
    {
        sheet.skills[0].experience = std::numeric_limits<float>::infinity();
    }
    SECTION("An invalid observation from another part of the capture")
    {
        sheet.personal.damage[1] = 1;
    }
    CHECK_FALSE(CaptureTalents(sheet));
}

TEST_CASE("Only a complete character can replace the save's player", "[join][talents][records]")
{
    auto sheet = CompleteSheet();
    REQUIRE(CanApplyTalents(sheet));

    SECTION("Missing base")
    {
        sheet.base.clear();
    }
    SECTION("No level")
    {
        sheet.level = 0;
    }
    SECTION("Invalid experience")
    {
        sheet.experience = -1;
    }
    SECTION("Bad skill threshold")
    {
        sheet.skills[0].threshold = std::numeric_limits<float>::quiet_NaN();
    }
    SECTION("Missing skill")
    {
        sheet.values.erase(23);
    }
    SECTION("Missing carry weight")
    {
        sheet.permanent.erase(32);
    }
    SECTION("Missing soul count")
    {
        sheet.values.erase(133);
    }
    SECTION("Wrong permanent index")
    {
        sheet.permanent.erase(24);
        sheet.permanent[133] = 3;
    }
    SECTION("Bad actor value")
    {
        sheet.values[25] = std::numeric_limits<float>::infinity();
    }
    SECTION("Rank zero would grant another rank")
    {
        sheet.perks[1] = 0;
    }
    SECTION("Unknown effect flags")
    {
        sheet.ingredients[12].effects = 16;
    }
    SECTION("Temporary book")
    {
        sheet.books[0xff000023] = {.read = true};
    }
    SECTION("Created word")
    {
        sheet.words = {0xff000001};
    }
    SECTION("Missing enchantment")
    {
        sheet.enchantments = {0};
    }
    SECTION("Spell count outside the wire format")
    {
        sheet.spells.resize(65536, 7);
    }
    SECTION("Tint name outside the wire format")
    {
        sheet.tints.push_back({std::string(65536, 'x')});
    }
    CHECK_FALSE(CanApplyTalents(sheet));
}

TEST_CASE("Being read and still offering a skill increase are independent book flags",
          "[join][talents][knowledge][req:party/each-players-own:R2]")
{
    CharacterSheet host, selected;
    host.books = {{7, {true, false}}, {8, {false, true}}, {9, {true, false}}, {10, {false, true}}};
    selected.books = {{7, {false, true}}, {8, {true, false}}, {10, {true, true}}};
    const auto restore = DecideKnowledge(host, selected);
    CHECK(restore.books.at(7) == BookKnowledge{false, true});
    CHECK(restore.books.at(8) == BookKnowledge{true, false});
    CHECK(restore.books.at(9) == BookKnowledge{});
    CHECK(restore.books.at(10) == BookKnowledge{true, true});
    CHECK(DecideKnowledge(selected, selected).books.empty());
}

TEST_CASE("Installation waits for its own talent changes, never replaying them",
          "[join][talents][req:party/each-players-own:R1]")
{
    using enum TalentStatus;
    CharacterSheet host, own;
    host.perks = {{5, 1}, {6, 3}};
    host.spells = {7, 9};
    own.perks = {{6, 2}};
    own.spells = {7, 8};
    const auto issued = DecideTalents(host, own, {});
    CHECK(ObserveTalents(issued, host, 0).status == Waiting);
    CHECK(ObserveTalents(issued, host, 119).status == Waiting);
    CHECK(ObserveTalents(issued, host, 120).status == Failed);
    CHECK(ObserveTalents(issued, own, 120).status == Ready);
    own.spells.push_back(19); // A different ability arrived in the meantime.
    CHECK(ObserveTalents(issued, own, 1).status == Ready);
    uint32_t pending{};
    SECTION("Perk still present")
    {
        own.perks[5] = 1;
        pending = 5;
    }
    SECTION("Wrong rank")
    {
        own.perks[6] = 3;
        pending = 6;
    }
    SECTION("Still has the host's spell")
    {
        own.spells.push_back(9);
        pending = 9;
    }
    SECTION("Missing a spell")
    {
        own.spells.pop_back();
        own.spells.pop_back();
        pending = 8;
    }
    CHECK(ObserveTalents(issued, own, 1).status == Waiting);
    const auto timeout = ObserveTalents(issued, own, 120);
    CHECK(timeout.status == Failed);
    CHECK(timeout.form == pending);
}
