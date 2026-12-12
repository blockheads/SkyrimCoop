#include <bit>
#include <catch2/catch.hpp>
#include <join/rules/Progress.h>
#include <limits>
#include <utility>

using namespace Coop;

namespace
{
Character Player()
{
    Character player{CharacterId{3}, {SubjectId{4}, LifeId{1}}, {{StackKey{kGold}, 20}}, StoryId{5}, 0, true, 6};
    auto& sheet = player.sheet.emplace();
    sheet.name = "Ana";
    sheet.base = "abc";
    sheet.spells = {10};
    sheet.perks = {{23, 1}};
    sheet.personal.globals[kMagicFavorites] = "ab";
    return player;
}
} // namespace

TEST_CASE("A guest checkpoints the installed character once, even without a sheet change",
          "[join][progress][req:features/session:R2]")
{
    const auto player = Player();
    CHECK(NextProgress({7}, {7}, true, ProgressFile::New) == ProgressWork::Idle);
    CHECK(NextProgress({7}, {7}, false, ProgressFile::New) == ProgressWork::ReadGuest);
    const auto plan = DecideProgress(player, *player.sheet, player, false, ProgressFile::New);
    REQUIRE(plan);
    CHECK(plan->store);
    CHECK_FALSE(plan->report);
    CHECK(NextProgress({7}, {7}, false, ProgressFile::Saved) == ProgressWork::Idle);
    CHECK(NextProgress({7}, {7}, false, ProgressFile::Saved, ProgressBoundary::Playing, 50, {}, true) ==
          ProgressWork::ReadGuest);
    CHECK(NextProgress({7}, {7, 1}, true, ProgressFile::New, ProgressBoundary::Playing, 50, {}, true) ==
          ProgressWork::ReadHost);
}

TEST_CASE("A burst needs one read and events during that read stay pending",
          "[join][progress][req:features/session:R2]")
{
    const auto last = Player();
    const auto saved = ProgressFile::Saved;
    constexpr uint64_t sampled = 10;
    REQUIRE(NextProgress({7}, {sampled}, false, saved) == ProgressWork::ReadGuest);
    auto busy = last;
    busy.sheet.reset();
    CHECK_FALSE(DecideProgress(last, *last.sheet, busy, false, saved));
    busy = last;
    busy.body.life = {};
    CHECK_FALSE(DecideProgress(last, *last.sheet, busy, false, saved));

    const auto unchanged = DecideProgress(last, *last.sheet, last, false, saved);
    REQUIRE(unchanged);
    CHECK_FALSE(unchanged->report);
    CHECK_FALSE(unchanged->store);
    CHECK(NextProgress({sampled}, {sampled}, false, saved) == ProgressWork::Idle);
    CHECK(NextProgress({sampled}, {11}, false, saved) == ProgressWork::ReadGuest);
}

TEST_CASE("A changed sheet or replacement life needs a report and only the guest writes to disk",
          "[join][progress][req:features/session:R2]")
{
    const auto last = Player();
    auto read = last;
    SECTION("New actor life")
    {
        read.body.life = LifeId{2};
    }
    SECTION("Base change of the same size")
    {
        read.sheet->base.back() = 'd';
    }
    SECTION("First observed personal script counter, still at zero")
    {
        read.sheet->personal.counters.emplace(0xfe0aa801, 0.f);
    }
    SECTION("Race menu tint")
    {
        read.sheet->tints.emplace_back().Alpha = 1;
    }
    SECTION("Level")
    {
        ++read.sheet->level;
    }
    SECTION("Skill increase")
    {
        ++read.sheet->skills[8].level;
    }
    SECTION("Partial skill experience at a menu close")
    {
        ++read.sheet->skills[8].experience;
    }
    SECTION("Skill book consumed")
    {
        read.sheet->books[15] = {.read = true};
    }
    SECTION("Legendary reset")
    {
        ++read.sheet->skills[8].legendary;
    }
    SECTION("Perk rank")
    {
        ++read.sheet->perks.at(23);
    }
    SECTION("Spell swap")
    {
        read.sheet->spells = {11};
    }
    SECTION("Dragon soul")
    {
        read.sheet->values[133] = 1;
    }
    SECTION("Word unlocked")
    {
        read.sheet->words = {42};
    }
    SECTION("Training")
    {
        ++read.sheet->personal.training;
    }
    SECTION("Magic favorite replaced")
    {
        read.sheet->personal.globals[kMagicFavorites] = "ac";
    }
    SECTION("Crafting discovery")
    {
        read.sheet->ingredients[8] = {1, 2};
    }
    for (const bool hosting : {true, false})
    {
        const auto plan = DecideProgress(last, *last.sheet, read, hosting, ProgressFile::Saved);
        REQUIRE(plan);
        CHECK(plan->report);
        CHECK(plan->store == !hosting);
    }
}

TEST_CASE("A local inventory or alive-state change can require only a guest file",
          "[join][progress][req:features/session:R2]")
{
    const auto last = Player();
    auto read = last;
    SECTION("Spent the last gold")
    {
        read.bag.clear();
    }
    SECTION("Wore the same item on the left")
    {
        auto worn = StackKey{ItemId{42}};
        worn.wornLeft = true;
        read.bag[worn] = 1;
    }
    SECTION("Died")
    {
        read.alive = false;
    }
    for (const bool hosting : {true, false})
    {
        const auto plan = DecideProgress(last, *last.sheet, read, hosting, ProgressFile::Saved);
        REQUIRE(plan);
        CHECK_FALSE(plan->report);
        CHECK(plan->store == !hosting);
    }
}

TEST_CASE("A failed guest write retries the captured record without another native read or report",
          "[join][progress][req:features/session:R2]")
{
    CHECK(NextProgress({5}, {5}, false, ProgressFile::Retry) == ProgressWork::RetryStore);
    CHECK(NextProgress({5}, {5}, false, ProgressFile::Failed) == ProgressWork::Failed);
    const auto last = Player();
    for (const auto file : {ProgressFile::Retry, ProgressFile::Failed})
    {
        CHECK(NextProgress({5}, {6}, false, file) == ProgressWork::ReadGuest);
        CHECK(NextProgress({5}, {5}, false, file, ProgressBoundary::Exit) == ProgressWork::ReadGuest);
        const auto plan = DecideProgress(last, *last.sheet, last, false, file);
        REQUIRE(plan);
        CHECK(plan->store);
        CHECK_FALSE(plan->report);
    }
}

TEST_CASE("A failed progress read waits before retrying unless the player saves or leaves",
          "[join][progress][req:features/session:R2]")
{
    using enum ProgressBoundary;
    CHECK_FALSE(CanReadProgress(Playing, 5249, 5000));
    CHECK(CanReadProgress(Playing, 5250, 5000));
    CHECK(CanReadProgress(Exit, 5001, 5000));
    CHECK(CanReadProgress(Save, 5001, 5000));
    CHECK(NextProgress({7}, {7}, false, ProgressFile::Failed, Exit) == ProgressWork::ReadGuest);
}

TEST_CASE("Saves and exit compare personal state even without a progress event",
          "[join][progress][req:features/session:R2]")
{
    auto last = Player();
    last.sheet->personal.effects = {{18, 0, 1, 30}};
    last.sheet->personal.cooldowns = {{25, 20}};
    auto read = last;
    auto& personal = read.sheet->personal;
    SECTION("Elapsed effect")
    {
        ++personal.effects.front().elapsed;
    }
    SECTION("Power ready")
    {
        personal.cooldowns.clear();
    }
    SECTION("Health changed")
    {
        personal.damage[0] = -12;
    }
    SECTION("Selected magic")
    {
        personal.leftSpell = 33;
        personal.rightSpell = 34;
        personal.voice = 35;
    }
    SECTION("Camera")
    {
        personal.firstPerson = true;
    }

    const auto saved = ProgressFile::Saved;
    const auto playing = DecideProgress(last, *last.sheet, read, false, saved);
    REQUIRE(playing);
    CHECK_FALSE(playing->report);
    CHECK_FALSE(playing->store);

    CHECK(NextProgress({7}, {7}, true, saved, ProgressBoundary::Save) == ProgressWork::ReadHost);
    const auto save = DecideProgress(last, *last.sheet, read, true, saved, ProgressBoundary::Save);
    REQUIRE(save);
    CHECK(save->report);
    CHECK_FALSE(save->store);

    CHECK(NextProgress({7}, {7}, false, saved, ProgressBoundary::Exit) == ProgressWork::ReadGuest);
    const auto plan = DecideProgress(last, *last.sheet, read, false, saved, ProgressBoundary::Exit);
    REQUIRE(plan);
    CHECK(plan->report);
    CHECK(plan->store);
}

TEST_CASE("A bag checkpoint can have a newer view than the host's last sheet",
          "[join][progress][req:features/session:R2]")
{
    const auto sent = Player();
    auto stored = sent;
    stored.bag.clear();
    stored.sheet->personal.firstPerson = true;
    const auto saved = ProgressFile::Saved;
    const auto item = DecideProgress(sent, *sent.sheet, stored, false, saved);
    REQUIRE(item);
    CHECK(item->store);
    CHECK_FALSE(item->report);

    const auto keepView = DecideProgress(stored, *sent.sheet, stored, false, saved, ProgressBoundary::Exit);
    REQUIRE(keepView);
    CHECK_FALSE(keepView->store);
    CHECK(keepView->report);

    auto reverted = stored;
    reverted.sheet->personal.firstPerson = false;
    const auto oldView = DecideProgress(stored, *sent.sheet, reverted, false, saved, ProgressBoundary::Exit);
    REQUIRE(oldView);
    CHECK(oldView->store);
    CHECK_FALSE(oldView->report);
}

TEST_CASE("A burst of practice has a trailing read without delaying levels or exit",
          "[join][progress][req:party/each-players-own:R5]")
{
    using enum ProgressBoundary;
    const auto saved = ProgressFile::Saved;
    const ProgressStamp seen{1, 4};
    CHECK(NextProgress(seen, {1, 5}, false, saved) == ProgressWork::Practice);
    CHECK(NextProgress(seen, {1, 9}, false, saved, Playing, 5999, 1000) == ProgressWork::Idle);
    CHECK(NextProgress(seen, {1, 9}, false, saved, Playing, 6000, 1000) == ProgressWork::Practice);
    CHECK(NextProgress(seen, seen, false, saved, Playing, 6000, 1000) == ProgressWork::Idle);
    CHECK(NextProgress(seen, {2, 5}, true, saved, Playing, 1001, 1000) == ProgressWork::ReadHost);
    CHECK(NextProgress(seen, {1, 5}, false, saved, Exit, 1001, 1000) == ProgressWork::ReadGuest);
}

TEST_CASE("A practice report includes only changed skill experience",
          "[join][progress][req:party/each-players-own:R5]")
{
    SkillExperience before{};
    before[17] = 20;
    auto after = before;
    CHECK(ChangedSkills(before, after).empty());
    after[1] = 0.125f;
    after[17] = 0;
    const auto changes = ChangedSkills(before, after);
    CHECK(changes == SkillUpdates{{1, 0.125f}, {17, 0}});
    CHECK(ValidPractice(changes));
    CHECK_FALSE(ValidPractice({{18, 1}}));
    CHECK_FALSE(ValidPractice({{2, -1}}));
    CHECK_FALSE(ValidPractice({{4, std::numeric_limits<float>::infinity()}}));
}

TEST_CASE("A guest checks personal fields at a steady interval even across a clock reset",
          "[join][progress][scripts][req:party/each-players-own:R9]")
{
    CHECK(ScriptCheckDue(false, 1000, {}));
    CHECK_FALSE(ScriptCheckDue(false, 10999, 1000));
    CHECK(ScriptCheckDue(false, 11000, 1000));
    CHECK(ScriptCheckDue(false, 10, 1000));
    CHECK_FALSE(ScriptCheckDue(true, 11000, 1000));
}

TEST_CASE("Personal rows report guest progress independent of timers and binding order",
          "[join][progress][scripts][req:party/each-players-own:R9]")
{
    auto previous = Player();
    auto& initial = previous.sheet->personal.scripts[100];
    initial.fields = {{"needs", "stage", FieldKind::Integer, 1}, {"needs", "age", FieldKind::ElapsedDays, 0}};
    initial.clocksKnown = true;
    initial.game = {74, true};
    auto seen = previous;
    auto& scripts = seen.sheet->personal.scripts;
    auto& quest = scripts.at(100);
    std::optional<ScriptUpdates> expected{std::in_place};
    SECTION("A newly bound quest needs a full report")
    {
        scripts[200].fields.push_back({"disease", "active", FieldKind::Boolean, 1});
        expected.reset();
    }
    SECTION("A stage changed in place")
    {
        ++quest.fields.front().bits;
        expected->push_back({100, {quest.fields.front()}});
        std::swap(quest.fields.front(), quest.fields.back());
    }
    SECTION("Another script uses the same variable name")
    {
        quest.fields.front().script = "other";
        expected.reset();
    }
    SECTION("A different type with identical bits")
    {
        quest.fields.front().kind = FieldKind::Boolean;
        expected.reset();
    }
    SECTION("The same fields were visited in a different order")
    {
        std::swap(quest.fields.front(), quest.fields.back());
    }
    SECTION("A busy quest was omitted")
    {
        scripts.clear();
    }
    SECTION("Only time passed")
    {
        quest.game.ticks = 31;
        quest.fields.back().bits = std::bit_cast<uint32_t>(0.5f);
    }
    SECTION("The timer heap was busy")
    {
        quest.clocksKnown = false;
        quest.game = {};
    }

    const auto& sent = *previous.sheet;
    CHECK(ChangedScriptFields(sent.personal.scripts, scripts) == expected);
    const auto playing = DecideProgress(previous, sent, seen, false, ProgressFile::Saved);
    REQUIRE(playing);
    CHECK_FALSE(playing->report);
    CHECK_FALSE(playing->store);
    const auto exiting = DecideProgress(previous, sent, seen, false, ProgressFile::Saved, ProgressBoundary::Exit);
    REQUIRE(exiting);
    CHECK(exiting->report);
    CHECK(exiting->store);
    const auto save = DecideProgress(previous, sent, seen, true, ProgressFile::Saved, ProgressBoundary::Save);
    REQUIRE(save);
    CHECK(save->report);
    CHECK_FALSE(save->store);

    ++seen.sheet->level;
    const auto level = DecideProgress(previous, sent, seen, false, ProgressFile::Saved);
    REQUIRE(level);
    CHECK(level->report);
    CHECK(level->store);
}

TEST_CASE("A final field reversal needs a report even when it matches the last file",
          "[join][progress][scripts][req:party/each-players-own:R9]")
{
    auto player = Player();
    player.sheet->personal.scripts[100].fields = {{"needs", "stage", FieldKind::Integer, 1}};
    auto sent = player.sheet->personal.scripts;
    sent.at(100).fields.front().bits = 2;
    for (auto boundary : {ProgressBoundary::Save, ProgressBoundary::Exit})
    {
        const auto plan = DecideProgress(player, *player.sheet, player, false, ProgressFile::Saved, boundary, &sent);
        REQUIRE(plan);
        CHECK(plan->report);
        CHECK_FALSE(plan->store);
    }
}
