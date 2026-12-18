#include <Wire/Archive.h>
#include <bit>
#include <catch2/catch.hpp>
#include <join/rules/Personal.h>
#include <join/rules/Progress.h>
#include <join/rules/Sheet.h>
#include <limits>
#include <string>
#include <utility>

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
    CHECK(Personal::CanCarry(0, 1, 0, 60));
    CHECK_FALSE(Personal::CanCarry(18, 1, 4, 60)); // Conjure Familiar
    for (const auto type : {1u, 17u, 18u, 22u, 36u, 37u, 46u})
        CHECK_FALSE(Personal::CanCarry(type, 1, 0, 60));
    CHECK_FALSE(Personal::CanCarry(0, 1, 1, 60));
    CHECK_FALSE(Personal::CanCarry(0, 1, 3, 60));
    CHECK(Personal::CanCarry(34, 1, 0, 60));
    CHECK_FALSE(Personal::CanCarry(0, 2, 0, 60));
    CHECK_FALSE(Personal::CanCarry(0, 1, 2, 60));
    CHECK_FALSE(Personal::CanCarry(0, 1, 4, 60));
    // A shrine's blessing (AltarTalosSpell FB99A and its nine siblings): a lasting Fortify (34) beside an instant
    // Cure Disease (3). Only the instant cure passes; a lasting one, or another instant archetype, does not.
    CHECK(Personal::CanCarry(3, 1, 0, 0));
    CHECK_FALSE(Personal::CanCarry(3, 1, 0, 60));
    CHECK_FALSE(Personal::CanCarry(3, 1, 1, 0));
    for (const auto type : {1u, 2u, 17u, 18u})
        CHECK_FALSE(Personal::CanCarry(type, 1, 0, 0));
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

TEST_CASE("A personal clock moves between calendars without interpreting an unrelated float as a timestamp",
          "[join][scripts][req:party/each-players-own:R9]")
{
    ScriptField fed{"playervampirequestscript", "::lastfeedtime_var", FieldKind::Float, std::bit_cast<uint32_t>(78.75f)};
    REQUIRE(Personal::StoreField(fed, 80.f));
    CHECK(fed.kind == FieldKind::ElapsedDays);
    CHECK(std::bit_cast<float>(fed.bits) == 1.25f);
    const auto local = Personal::LoadField(fed, fed, 1.f);
    REQUIRE(local);
    CHECK(std::bit_cast<float>(*local) == -0.25f);
    ScriptField mod{"waterneed", "::lastfeedtime_var", FieldKind::Float, std::bit_cast<uint32_t>(78.75f)};
    REQUIRE(Personal::StoreField(mod, 80.f));
    CHECK(mod.kind == FieldKind::Float);
    CHECK(Personal::LoadField(mod, mod, 1.f) == mod.bits);
    CHECK_FALSE(Personal::LoadField(mod, fed, 1.f));
    auto changed = mod;
    changed.kind = FieldKind::Integer;
    CHECK_FALSE(Personal::LoadField(mod, changed, 1.f));
}

TEST_CASE("An inherited Survival clock uses hours while a mod's unrelated field keeps its exact value",
          "[join][scripts][req:party/each-players-own:R9]")
{
    ScriptField need{"otherneed", "::lasttimeingamehours_var", FieldKind::Float, std::bit_cast<uint32_t>(45.f)};
    auto similar = need;
    REQUIRE(Personal::StoreField(need, 2.f, "survival_needbase"));
    CHECK(need.kind == FieldKind::ElapsedDays);
    CHECK(std::bit_cast<float>(need.bits) == 0.125f);
    const auto local = Personal::LoadField(need, need, 4.f);
    REQUIRE(local);
    CHECK(std::bit_cast<float>(*local) == 93.f);
    REQUIRE(Personal::StoreField(similar, 2.f, "otherneed"));
    CHECK(similar.kind == FieldKind::Float);
    CHECK(std::bit_cast<float>(similar.bits) == 45.f);
    CHECK_FALSE(Personal::LoadField(need, similar, 4.f));
}

TEST_CASE("Restore matches the complete local script layout before changing a single variable",
          "[join][scripts][req:party/each-players-own:R9]")
{
    PersonalQuest saved;
    saved.fields = {{"first", "counter", FieldKind::Integer, 7}, {"second", "counter", FieldKind::Boolean, 1}};
    auto here = saved;
    std::swap(here.fields[0], here.fields[1]);
    const auto values = Personal::LoadFields(saved, here, 2.f);
    REQUIRE(values);
    CHECK(*values == std::vector<uint32_t>{1, 7});
    here.fields.back().kind = FieldKind::Float;
    CHECK_FALSE(Personal::LoadFields(saved, here, 2.f));
    here.fields.back() = here.fields.front();
    CHECK_FALSE(Personal::LoadFields(saved, here, 2.f));
    CHECK_FALSE(Personal::LoadFields(here, here, 2.f));
    here.fields.pop_back();
    CHECK_FALSE(Personal::LoadFields(saved, here, 2.f));
    CHECK_FALSE(Personal::LoadFields(here, saved, 2.f));
}

TEST_CASE("A quest timer keeps a repeating interval or one remaining delay through clock wrap",
          "[join][scripts][req:party/each-players-own:R9]")
{
    CHECK(Personal::Timer({240, 87, false}, 230) == ScriptTimer{87, false});
    CHECK(Personal::Timer({240, 87, true}, 230) == ScriptTimer{10, true});
    CHECK(Personal::Timer({240, 87, true}, 241) == ScriptTimer{1, true});
    CHECK(Personal::Timer({4, 87, true}, UINT32_MAX - 2) == ScriptTimer{7, true});
    CHECK(Personal::Timer({}, 240) == ScriptTimer{});
}

TEST_CASE("An unportable personal script leaves the rest of a character available",
          "[join][scripts][req:party/each-players-own:R9]")
{
    PersonalState seen;
    seen.training = 3;
    seen.scripts[100].fields = {{"thirst", "water", FieldKind::Integer, 3}};
    seen.scripts[101].fields = {{"changed", "race", FieldKind::Race, 0xff000444}};
    seen.scripts[102].fields = {{"broken", "duration", FieldKind::Float, 0x7fc00000}};
    seen.scripts[103].game = {0, true};
    seen.scripts[104].fields.resize(kMaxScriptFields + 1);
    seen.scripts[105].fields.assign(2, seen.scripts[100].fields.front());
    seen.scripts[0xff000001] = {};
    CHECK_FALSE(Personal::Valid(seen));
    const auto carried = Personal::Capture(seen);
    REQUIRE(carried);
    CHECK(carried->training == 3);
    REQUIRE(carried->scripts.size() == 1);
    CHECK(carried->scripts.at(100) == seen.scripts.at(100));
}

TEST_CASE("A bad quest cannot consume the last slot or evict an earlier personal quest",
          "[join][scripts][req:party/each-players-own:R9]")
{
    PersonalState player;
    for (uint32_t i = 1; i < kMaxPersonalQuests; ++i)
        REQUIRE(Personal::StoreQuest(player.scripts, 0xfe000000 + i, {}));
    PersonalQuest broken;
    broken.real = {0, true};
    const bool storedBroken = Personal::StoreQuest(player.scripts, 100, std::move(broken));
    CHECK_FALSE(storedBroken);
    CHECK_FALSE(Personal::StoreQuest(player.scripts, 0xfe000001, {}));

    PersonalQuest full;
    for (uint32_t i = 0; i < kMaxScriptFields; ++i)
        full.fields.push_back({"needs", std::to_string(i), FieldKind::Integer, i});
    const bool storedFull = Personal::StoreQuest(player.scripts, 101, std::move(full));
    REQUIRE(storedFull);
    CHECK_FALSE(Personal::StoreQuest(player.scripts, 1, {}));
    REQUIRE(player.scripts.size() == kMaxPersonalQuests);
    const auto carried = Personal::Capture(player);
    REQUIRE(carried);
    CHECK(carried->scripts == player.scripts);
    PersonalState received;
    REQUIRE(Wire::FromBytes(Wire::ToBytes(*carried), received));
    CHECK(received.scripts == player.scripts);

    // The independent capture guard trims synthetic input too. The wire refuses an oversized sender.
    player.scripts[0xfe00ffff] = {};
    CHECK_FALSE(Wire::FromBytes(Wire::ToBytes(player), received));
    CHECK(Personal::Capture(player) == carried);
}

TEST_CASE("A changed script layout distinguishes unmatched fields from the other rows lost with the quest",
          "[join][scripts][req:party/each-players-own:R9]")
{
    PersonalQuest saved;
    saved.fields = {{"effect", "stage", FieldKind::Integer, 1}, {"timer", "stage", FieldKind::Boolean, 1}};
    auto here = saved;
    here.fields[1].bits = 0;
    std::swap(here.fields[0], here.fields[1]);
    CHECK(Personal::UnmatchedRows(saved, here) == 0);
    REQUIRE(Personal::LoadFields(saved, here, 1.f));
    here.fields.push_back({"new", "added", FieldKind::Boolean, 0});
    CHECK(Personal::UnmatchedRows(saved, here) == 0);
    CHECK_FALSE(Personal::LoadFields(saved, here, 1.f));
    here.fields[0].kind = FieldKind::Integer;
    CHECK(Personal::UnmatchedRows(saved, here) == 1);
    here.fields[1].script = "other";
    CHECK(Personal::UnmatchedRows(saved, here) == 2);
    CHECK_FALSE(Personal::LoadFields(saved, here, 1.f));
}

TEST_CASE("Five Survival quests with the shipped scalar field counts fit a portable sheet",
          "[join][scripts][req:party/each-players-own:R9]")
{
    CharacterSheet sheet;
    sheet.name = "Ana";
    sheet.base = "abc";
    for (uint8_t key = 6; key <= 26; ++key)
        sheet.values[key] = 20.f;
    sheet.values[32] = sheet.values[133] = 0.f;
    sheet.permanent = {{24, 100.f}, {25, 100.f}, {26, 100.f}, {32, 0.f}};
    const auto baseline = Wire::ToBytes(sheet).size();
    CHECK(baseline == 424);

    // PEX declaration lengths, including inherited slots. Use unique names of the same total length.
    // Each nonzero float and negative integer uses five varint bytes, all other sample values use one.
    const auto add = [&](uint32_t id, const std::string& script, size_t count, size_t letters, size_t wide) {
        PersonalQuest quest;
        quest.clocksKnown = true;
        if (wide)
            quest.game = {1, true};
        for (size_t i = 0; i < count; ++i)
        {
            auto name = std::to_string(i);
            name.resize(letters / count + (i < letters % count ? 1u : 0u), 'a');
            quest.fields.push_back({script, std::move(name), FieldKind::Integer, i < wide ? UINT32_MAX : 1u});
        }
        const bool stored = Personal::StoreQuest(sheet.personal.scripts, id, std::move(quest));
        REQUIRE(stored);
    };
    add(0xfe000894, "survival_needhunger", 17, 316, 8);
    add(0xfe000896, "survival_needcold", 53, 1185, 15);
    add(0xfe000897, "survival_playerinfo", 2, 36, 0);
    add(0xfe000898, "survival_conditionsscript", 7, 160, 0);
    add(0xfe000899, "survival_needexhaustion", 16, 306, 8);
    REQUIRE(ValidSheet(sheet));
    const auto bytes = Wire::ToBytes(sheet);
    CHECK(bytes.size() == baseline + 4357);
    CharacterSheet received;
    REQUIRE(Wire::FromBytes(bytes, received));
    CHECK(received == sheet);

    auto& local = sheet.personal.scripts;
    --local.at(0xfe000894).fields.front().bits;
    --local.at(0xfe000896).fields.front().bits;
    auto& remote = received.personal.scripts;
    const auto edits = ChangedScriptFields(remote, local);
    REQUIRE(edits);
    REQUIRE(edits->size() == 2);
    CHECK(edits->front().fields.size() == 1);
    CHECK(edits->back().fields.size() == 1);
    const ScriptFieldUpdate update{CharacterId{1}, {SubjectId{2}, LifeId{3}}, *edits};
    CHECK(Wire::ToBytes(update).size() < 128);
    REQUIRE(Personal::ApplyScriptFields(&remote, *edits) == Personal::FieldResult::Updated);
    CHECK(received == sheet);
    CHECK(Personal::ApplyScriptFields(&remote, *edits) == Personal::FieldResult::Unchanged);
}

TEST_CASE("A missing quest requires a sheet only for a wholly valid field report",
          "[join][scripts][req:party/each-players-own:R9]")
{
    using enum Personal::FieldResult;
    const ScriptField row{"needs", "stage", FieldKind::Integer, 1};
    QuestStates states;
    states[100].fields = {row};
    ScriptUpdates changes{{100, {row}}, {101, {row}}};
    changes.front().fields.front().bits = 2;
    CHECK(Personal::ApplyScriptFields(&states, changes) == NeedSheet);
    CHECK(states.at(100).fields.front() == row);
    CHECK(Personal::ApplyScriptFields(nullptr, changes) == NeedSheet);
    changes.back().fields.push_back(row);
    CHECK(Personal::ApplyScriptFields(&states, changes) == Invalid);
    CHECK(Personal::ApplyScriptFields(nullptr, changes) == Invalid);
    CHECK(states.at(100).fields.front() == row);
}
