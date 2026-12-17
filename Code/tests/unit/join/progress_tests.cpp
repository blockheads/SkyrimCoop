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
    CHECK(NextProgress({7}, {7}, false, ProgressFile::Saved, ProgressBoundary::Playing, 50, {}, {.renamed = true}) ==
          ProgressWork::ReadGuest);
    CHECK(NextProgress({7}, {7, 1}, true, ProgressFile::New, ProgressBoundary::Playing, 50, {}, {.renamed = true}) ==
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
    for (const auto boundary : {ProgressBoundary::Save, ProgressBoundary::Exit})
    {
        const auto plan = DecideProgress(player, *player.sheet, player, false, ProgressFile::Saved, boundary,
                                         {.scripts = &sent});
        REQUIRE(plan);
        CHECK(plan->report);
        CHECK_FALSE(plan->store);
    }
}

TEST_CASE("A sparse report remembers just the changed values and leaves both clocks at the last full report",
          "[join][progress][scripts][req:party/each-players-own:R9]")
{
    QuestStates sheet;
    auto& quest = sheet[100];
    quest.fields = {{"needs", "stage", FieldKind::Integer, 1}, {"needs", "age", FieldKind::ElapsedDays, 0}};
    quest.clocksKnown = true;
    quest.game = {80, true};
    auto sample = sheet;
    sample.at(100).game = {};
    sample.at(100).fields.back().bits = std::bit_cast<uint32_t>(0.5f);
    const ScriptViews views{sheet, sheet};
    auto plan = DecideScripts({}, views, sample);
    CHECK_FALSE(plan.sheet);
    CHECK(plan.rows.empty());
    CHECK_FALSE(plan.keep.sent);

    sample.at(100).fields.front().bits = 2;
    plan = DecideScripts({}, views, sample);
    CHECK_FALSE(plan.sheet);
    CHECK(plan.rows == ScriptUpdates{{100, {sample.at(100).fields.front()}}});
    auto expected = sheet;
    expected.at(100).fields.front().bits = 2;
    CHECK(plan.keep.sent == expected);
    CHECK_FALSE(plan.keep.fileNewer);

    const ScriptViews queued{sheet, sheet, true};
    const auto repeat = DecideScripts(plan.keep, queued, sample);
    CHECK_FALSE(repeat.sheet);
    CHECK(repeat.rows.empty());
    CHECK(repeat.keep.sent == expected);
    SECTION("Two edits before submission need one complete sheet")
    {
        const auto reverse = DecideScripts(plan.keep, queued, sheet);
        CHECK(reverse.sheet);
        CHECK(reverse.rows.empty());
        CHECK(reverse.keep.sent == expected); // Retain this until a full read succeeds.
    }
    SECTION("A reversal after submission is another sparse report")
    {
        const auto reverse = DecideScripts(plan.keep, views, sheet);
        CHECK_FALSE(reverse.sheet);
        CHECK(reverse.rows == ScriptUpdates{{100, {quest.fields.front()}}});
        CHECK(reverse.keep.sent == sheet);
    }
}

TEST_CASE("A bag write, a reward and a busy binding preserve the newest known guest values",
          "[join][progress][scripts][req:party/each-players-own:R9]")
{
    QuestStates sheet;
    sheet[100].fields = {{"needs", "stage", FieldKind::Integer, 1}};
    auto file = sheet;
    file.at(100).fields.front().bits = 2;
    const ScriptViews views{file, sheet};
    const ScriptHistory stored{.fileNewer = true};
    CHECK(stored.Latest(views) == file);
    SECTION("An empty sample leaves the unsent file value intact")
    {
        const auto empty = DecideScripts(stored, views, {});
        CHECK(empty.keep.fileNewer);
        CHECK(empty.keep.Latest(views) == file);
        CHECK(empty.rows.empty());
    }
    SECTION("A return to the reported value wins even without traffic")
    {
        const auto reversed = DecideScripts(stored, views, sheet);
        CHECK_FALSE(reversed.sheet);
        CHECK(reversed.rows.empty());
        CHECK_FALSE(reversed.keep.fileNewer);
        CHECK(reversed.keep.Latest(views) == sheet);
    }
    SECTION("A readable quest and a missing binding still carry the known file edit")
    {
        auto observed = file;
        observed[200].fields = {{"cold", "value", FieldKind::Integer, 8}};
        auto reported = sheet;
        reported[200] = observed.at(200);
        const ScriptViews both{observed, reported};
        auto partial = observed;
        partial.erase(100);
        const auto plan = DecideScripts(stored, both, partial);
        CHECK(plan.rows == ScriptUpdates{{100, {file.at(100).fields.front()}}});
        CHECK(plan.keep.sent == observed);
        CHECK_FALSE(plan.keep.fileNewer);
    }
    SECTION("A completed reward establishes its own baseline and preserves previously sent busy quests")
    {
        ScriptHistory previous;
        previous.sent = file;
        QuestStates reward;
        reward[200].fields = {{"cold", "value", FieldKind::Integer, 8}};
        const ScriptViews repairing{file, sheet, false, true};
        const auto missing = DecideScripts(previous, repairing, reward, ScriptRead::Reward);
        CHECK(missing.sheet);
        const auto plan = DecideScripts(previous, views, reward, ScriptRead::Reward);
        CHECK_FALSE(plan.sheet);
        CHECK(plan.rows.empty());
        reward[100] = file.at(100);
        CHECK(plan.keep.sent == reward);
        CHECK(missing.keep.sent == reward);
        CHECK_FALSE(DecideScripts(previous, repairing, reward, ScriptRead::Reward).sheet);
        CHECK_FALSE(plan.keep.fileNewer);
        const auto reverted = DecideScripts(plan.keep, views, sheet);
        CHECK(reverted.rows == ScriptUpdates{{100, {sheet.at(100).fields.front()}}});
    }
}

TEST_CASE("The checkpoint decides separately what the guest reports and what the file remembers",
          "[join][progress][scripts][req:party/each-players-own:R9]")
{
    auto player = Player();
    auto& sheet = player.sheet->personal.scripts;
    sheet[100].fields = {{"needs", "stage", FieldKind::Integer, 1}};
    const ScriptViews views{sheet, sheet};
    auto seen = sheet;
    seen.at(100).fields.front().bits = 2;
    SECTION("A bag-only checkpoint leads the report until the next sample")
    {
        const auto bag = DecideScripts({}, views, seen, ScriptRead::Checkpoint, {.store = true});
        CHECK(bag.keep.fileNewer);
        CHECK_FALSE(bag.keep.sent);
        CHECK_FALSE(bag.sheet);
        CHECK(bag.rows.empty());
    }
    SECTION("A concurrent field check also brings the host up to date")
    {
        const auto both = DecideScripts({}, views, seen, ScriptRead::Sample, {.store = true});
        CHECK_FALSE(both.keep.fileNewer);
        CHECK(both.keep.sent == seen);
        CHECK_FALSE(both.sheet);
        CHECK(both.rows.size() == 1);
    }
    SECTION("A complete report supersedes edits and the older file")
    {
        const auto full = DecideScripts({seen, true}, views, sheet, ScriptRead::Sample, {.report = true});
        CHECK(full.sheet);
        CHECK(full.rows.empty());
        CHECK_FALSE(full.keep.sent);
        CHECK_FALSE(full.keep.fileNewer);
    }
    SECTION("A layout change cannot establish a slot with a sparse edit")
    {
        seen.at(100).fields.front().name = "new";
        const auto layout = DecideScripts({}, views, seen);
        CHECK(layout.sheet);
        CHECK(layout.rows.empty());
        CHECK_FALSE(layout.keep.sent);
    }
    SECTION("Repair and reward requests can force an unchanged report without a write")
    {
        const auto plan = DecideProgress(player, *player.sheet, player, false, ProgressFile::Saved,
                                         ProgressBoundary::Playing, {.requested = true});
        REQUIRE(plan);
        CHECK(plan->report);
        CHECK_FALSE(plan->store);
    }
    SECTION("Practice reset to the file value still needs a report")
    {
        auto practice = ExperienceOf(*player.sheet);
        ++practice.front();
        const auto plan = DecideProgress(player, *player.sheet, player, false, ProgressFile::Saved,
                                         ProgressBoundary::Playing, {.practice = &practice});
        REQUIRE(plan);
        CHECK(plan->report);
        CHECK_FALSE(plan->store);
    }
}

TEST_CASE("Script sampling shares a practice frame and yields to a full checkpoint or a pending write",
          "[join][progress][scripts][req:party/each-players-own:R9]")
{
    using enum ProgressWork;
    const auto work = [](ProgressTrigger trigger, ProgressStamp revision = {}, ProgressFile file = ProgressFile::Saved) {
        return NextProgress({}, revision, false, file, ProgressBoundary::Playing, 10000, {}, trigger);
    };
    CHECK(work({.fields = true}) == Fields);
    CHECK(work({.fields = true}, {0, 1}) == Practice);
    CHECK(work({.fields = true}, {1, 0}) == ReadGuest);
    CHECK(work({.fields = true, .repair = true}, {0, 1}) == ReadGuest);
    CHECK(work({.repair = true}, {}, ProgressFile::Retry) == RetryStore);
    CHECK(work({.repair = true, .unavailable = true}) == ReadGuest);
    CHECK(work({.reward = true}) == ReadGuest);
    CHECK(work({.reward = true, .unavailable = true}) == Idle);
    CHECK(work({.fields = true, .reward = true, .unavailable = true}) == ReadGuest);
    CHECK(work({.reward = true, .unavailable = true}, {0, 1}) == ReadGuest);
    CHECK(work({.repair = true, .accepting = false}, {1, 1}) == Idle);
    CHECK(NextProgress({}, {}, false, ProgressFile::Saved, ProgressBoundary::Exit, 0, {}, {.accepting = false}) ==
          ReadGuest);
}

TEST_CASE("Repair, reward and a ten-second check share one read for the active guest life",
          "[join][progress][scripts][req:party/each-players-own:R9]")
{
    using enum ProgressWork;
    const ActorLife previous{SubjectId{3}, LifeId{1}};
    const ActorLife next{previous.actor, LifeId{2}};
    const bool due = ScriptCheckDue(false, 10000, 0);
    REQUIRE(due);
    struct Case
    {
        ProgressTrigger trigger;
        ProgressWork work{};
        bool sameLifeFull{}, newLifeFull{};
    };
    constexpr auto saved = ProgressFile::Saved;
    constexpr auto playing = ProgressBoundary::Playing;
    for (const auto& row : {
             Case{{}, Idle, false, false},
             Case{{.fields = due}, Fields, false, true},
             Case{{.repair = true}, ReadGuest, true, true},
             Case{{.reward = true}, ReadGuest, true, true},
             Case{{.fields = due, .repair = true}, ReadGuest, true, true},
             Case{{.fields = due, .reward = true}, ReadGuest, true, true},
             Case{{.reward = true, .repair = true}, ReadGuest, true, true},
             Case{{.fields = due, .reward = true, .repair = true}, ReadGuest, true, true},
         })
    {
        for (const bool accepting : {false, true})
        {
            auto trigger = row.trigger;
            trigger.accepting = accepting;
            CAPTURE(accepting, trigger.fields, trigger.reward, trigger.repair);
            const auto work = NextProgress({}, {}, false, saved, playing, 10000, {}, trigger);
            CHECK(work == (accepting ? row.work : Idle));
            CHECK(FullProgressRead(work, previous, previous) == (accepting && row.sameLifeFull));
            CHECK(FullProgressRead(work, previous, next) == (accepting && row.newLifeFull));
        }
    }
}

TEST_CASE("Checkpoint cancellation and final reads use the requested life", "[join][progress]")
{
    const ActorLife life{SubjectId{1}, LifeId{2}};
    CHECK(PlanRepair({}, false, life, 0) == RepairStep::None);
    CHECK(PlanRepair(life, true, ActorLife{}, 2) == RepairStep::None);
    CHECK(PlanRepair(life, false, ActorLife{}, 2) == RepairStep::Cancel);
    CHECK(PlanRepair(life, false, life, 1) == RepairStep::Read);
    CHECK(PlanRepair(life, false, life, 2) == RepairStep::FinalRead);
    CHECK(PlanRepair(life, false, {}, 2) == RepairStep::FinalRead);
    CHECK(FreshName(2, 1, "Ana", "Kai"));
    CHECK_FALSE(FreshName(2, 2, "Ana", "Kai"));
    CHECK_FALSE(FreshName(2, 1, "", "Kai"));
}

TEST_CASE("A guest exit needs a stable read and a surviving file", "[join][progress]")
{
    const auto who = Player();
    CHECK_FALSE(DecideProgress(who, *who.sheet, who, false, ProgressFile::Saved, ProgressBoundary::Exit,
                               {.revisionChanged = true}));
    CHECK(VerifyProgressFile(false, ProgressBoundary::Exit));
    CHECK_FALSE(VerifyProgressFile(true, ProgressBoundary::Exit));
    CHECK_FALSE(VerifyProgressFile(false, ProgressBoundary::Playing));
    CHECK(StoreProgress({}, false));
    CHECK_FALSE(StoreProgress({}, true));
    CHECK(StoreProgress({.store = true}, {}));
    const auto fresh = NextProgress({5}, {6}, false, ProgressFile::Retry);
    REQUIRE(fresh == ProgressWork::ReadGuest);
    CHECK(StoredProgress(true, fresh) == std::pair{ProgressFile::Saved, ProgressResult::Ready});
    const auto [retryFile, firstFailure] = StoredProgress(false, fresh);
    CHECK(retryFile == ProgressFile::Retry);
    CHECK(firstFailure == ProgressResult::WriteFailed);
    CHECK(NextProgress({6}, {6}, false, retryFile) == ProgressWork::RetryStore);
    const auto [failedFile, exhausted] = StoredProgress(false, ProgressWork::RetryStore);
    CHECK(failedFile == ProgressFile::Failed);
    CHECK(exhausted == ProgressResult::WriteFailed);
    CHECK(NextProgress({6}, {6}, false, failedFile) == ProgressWork::Failed);
    CHECK(StoredProgress(true, ProgressWork::RetryStore) == std::pair{ProgressFile::Saved, ProgressResult::Ready});
}
