#include <Messages/CharacterSheetMessages.h>
#include <fake/FakePlay.h>
#include <fake/FakeScripts.h>
#include <fake/RewardGames.h>
#include <game/GameInput.h>
#include <game/Progress.h>
#include <world/rules/Console.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint32_t perk = 0xFE123ABC, power = 0x02008125, word = 0x13E22, title = 0xA2C8E;
const StoryReward soul{.kind = Award::ModActorValue, .amount = 1.f, .name = "DragonSouls"};
} // namespace

TEST_CASE_METHOD(RewardGames, "Each character receives the base XP, explicit levels and perks through its own game",
                 "[rewards][req:party/the-partys:R2][req:party/each-players-own:R5]")
{
    RewardPlayer other{cy, third, CharacterId{0x1111222233334444}, 303};
    RewardPlayer last{PlayerId{53}, {SubjectId{57}, LifeId{2}}, CharacterId{904}, 404};
    Start();
    Join(away);
    Join(other);
    Join(last);
    home.native.multiplier = 2;
    away.native.multiplier = 3;
    other.native.multiplier = 4;
    last.native.multiplier = .5f;
    const bool guestTurnIn = GENERATE(false, true);
    const ScriptInvocation turnIn{host.ScriptInput()->View(),
                                  {world, {{}, {}, guestTurnIn ? ben : ana, guestTurnIn ? second : first}, 40}};
    const StoryReward award{.kind = Award::AdvanceSkill, .amount = 10, .name = "Alteration"};
    const auto grant = turnIn.PlanAward({.self = 0x14}, award).grant;
    REQUIRE(grant);
    REQUIRE(home.native.Apply(award, false, std::make_shared<std::atomic_bool>(false)));
    host.ScriptInput()->Granted(*grant);
    const auto direct = [&](const StoryReward& aReward) {
        const ScriptInvocation call{host.ScriptInput()->View(), {world}};
        const auto shared = call.PlanAward({.self = 0x14}, aReward).grant;
        REQUIRE(shared);
        REQUIRE(home.native.Apply(aReward, false, std::make_shared<std::atomic_bool>(false)));
        host.ScriptInput()->Granted(*shared);
    };
    direct({.kind = Award::IncrementSkill, .name = "OneHanded"});
    direct({.kind = Award::IncrementSkillBy, .count = 5, .name = "OneHanded"});
    direct({.kind = Award::AddPerkPoints, .count = 2});
    direct({Award::AddPerk, perk});
    direct({.kind = Award::ModActorValue, .amount = 25.f, .name = "CarryWeight"});
    CHECK_FALSE(host.SavingRecords());
    Frame(32);
    for (const auto* player : {&home, &away, &other, &last})
    {
        const auto current = host.PlayingCharacter(player->seat);
        REQUIRE(current);
        REQUIRE(current->sheet);
        CHECK(current->receivedThrough == 6);
        CHECK(current->sheet->skills[12].experience == 10 * player->native.multiplier);
        CHECK(current->sheet->skills[0].experience == 0);
        CHECK(current->sheet->skills[0].level == 6);
        CHECK(current->sheet->perkPoints == 2);
        CHECK(current->sheet->perks.contains(perk));
        CHECK(current->sheet->permanent.at(32) == 325);
        CHECK(player->native.applied == home.native.applied);
    }
    REQUIRE(home.native.applied.size() == 6);
    CHECK(home.native.applied.front() == award);
    CHECK_FALSE(away.native.quiet.front());

    const ScriptInvocation picked{host.ScriptInput()->View(), {world, {{}, {}, ben, second}}};
    const auto personal = picked
                              .PlanAward({.self = 0x14, .script = "FavorDialogueScript", .function = "Persuade"},
                                         {.kind = Award::AdvanceSkill, .amount = 4.f, .name = "Speechcraft"})
                              .grant;
    REQUIRE(personal);
    host.ScriptInput()->Granted(*personal);
    Story({Award::Relationship, 0x1414D, 4});
    direct({Award::RemovePerk, perk});
    Frame(12);
    REQUIRE(away.native.applied.size() == 9);
    CHECK(away.native.applied.at(6).name == "Speechcraft");
    CHECK(away.save.sheet->skills[11].experience == 12);
    CHECK(last.native.applied.size() == 8);
    CHECK(other.native.applied.size() == 8);
    CHECK(home.native.applied.size() == 8);
    CHECK(away.native.ranks.at(0x1414D) == 4);
    CHECK(other.native.ranks == home.native.ranks);
    for (const auto player : {ana, ben, cy, last.seat})
    {
        const auto current = host.PlayingCharacter(player);
        REQUIRE(current);
        CHECK(current->receivedThrough == 8);
        CHECK_FALSE(current->sheet->perks.contains(perk));
    }
}

TEST_CASE_METHOD(RewardGames, "One teaching and one soul reach all three players and only the spender unlocks a word",
                 "[dragonborn][rewards][req:party/the-partys:R3][req:party/each-players-own:R4]")
{
    RewardPlayer other{cy, third, CharacterId{0x1111222233334444}, 303};
    Start();
    Join(away);
    Join(other);
    const bool guest = GENERATE(false, true);
    const auto learned = guest ? word + 1 : word;
    ScriptInvocation script{host.ScriptInput()->View(), {world}};
    if (guest)
        script.cause.line = {{}, {}, ben, second};
    for (const auto& award : {StoryReward{Award::TeachWord, learned}, soul})
    {
        const auto gift = script.PlanAward({.self = 0x14}, award).grant;
        REQUIRE(gift);
        REQUIRE(gift->only == PlayerId{});
        Story(gift->reward);
    }
    Frame(24);
    for (const auto* player : {&home, &away, &other})
    {
        REQUIRE(player->save.sheet);
        CHECK(player->native.applied == std::vector<StoryReward>{{Award::TeachWord, learned}, soul});
        CHECK(player->native.quiet == std::vector<bool>{false, false});
        CHECK(player->native.learned.contains(learned));
        CHECK(player->save.sheet->values.at(133) == 1);
        CHECK(player->save.sheet->words.empty());
    }

    away.save.sheet->values[133] = 0;
    away.save.sheet->words.push_back(learned);
    away.game.ReportCharacter(guestId, second, *away.save.sheet);
    Frame(10);
    const auto spender = host.PlayingCharacter(ben);
    REQUIRE(spender);
    REQUIRE(spender->sheet);
    CHECK(spender->sheet->values.at(133) == 0);
    CHECK(spender->sheet->words == std::vector{learned});
    CHECK(home.save.sheet->values.at(133) == 1);
    CHECK(other.save.sheet->values.at(133) == 1);
    CHECK(home.save.sheet->words.empty());
    CHECK(other.save.sheet->words.empty());
    Story({Award::TeachWord, word + 2});
    Story({Award::UnlockWord, word + 2});
    Frame(16);
    CHECK(home.save.sheet->words == std::vector{word + 2});
    CHECK(other.save.sheet->words == home.save.sheet->words);
    CHECK(away.save.sheet->words == std::vector{learned, word + 2});
}

TEST_CASE_METHOD(RewardGames, "Harbinger and Beast Form are shared, transformation and personal factions are not",
                 "[dragonborn][rewards][req:party/the-partys:R2][req:party/the-partys:R3]")
{
    Start();
    Join(away);
    const StoryReward harbinger{Award::AddToFaction, 0x1070DD};
    const StoryReward beast{Award::AddSpell, 0x92C48};
    ScriptInvocation line{host.ScriptInput()->View(), {world, {{}, {}, ben, second}}};
    const auto gift = line.PlanAward({.self = 0x14}, harbinger).grant;
    REQUIRE(gift);
    REQUIRE(gift->only == PlayerId{});
    Story(gift->reward);
    Story(beast);
    Frame(14);
    CHECK(home.native.factions.contains(harbinger.form));
    CHECK(away.native.factions == home.native.factions);
    REQUIRE(away.save.sheet);
    CHECK(away.save.sheet->spells == std::vector{beast.form});
    CHECK(home.save.sheet->spells == away.save.sheet->spells);
    CHECK_FALSE(line.PlanAward({.self = 0x14, .body = true}, {Award::AddToFaction, 0x91822}).grant);
    line.cause.personal = true;
    CHECK_FALSE(line.PlanAward({.self = 0x14}, harbinger).grant);
    Frame(10);
    CHECK(away.native.applied == std::vector{harbinger, beast});
    CHECK(home.native.applied == away.native.applied);
}

TEST_CASE_METHOD(RewardGames, "A new character catches up through a transfer and a returning one keeps a spent soul",
                 "[rewards][dragonborn][req:party/the-partys:R2][req:party/the-partys:R3]"
                 "[req:party/each-players-own:R4][req:general/arriving-later:R3][req:general/arriving-later:R5]")
{
    Start();
    REQUIRE(host.Grant({token, 3}));
    Story({Award::TeachWord, word});
    Story(soul);
    Story({.kind = Award::AddSpell, .form = power, .verbose = true});
    Frame(10);
    Begin(away);
    Story({Award::RemoveSpell, power});
    Story({Award::AddToFaction, title});
    Frame();
    REQUIRE(host.Grant({token, 2}));
    REQUIRE(away.native.applied.empty());
    Finish(away);
    Frame(20);
    REQUIRE(away.save.sheet);
    CHECK(away.native.learned.contains(word));
    CHECK(away.native.factions.contains(title));
    CHECK(away.native.quiet == std::vector<bool>(5, true));
    CHECK(away.save.sheet->spells.empty());
    CHECK(away.save.sheet->values.at(133) == 1);
    CHECK(away.bag.bag.at(StackKey{token}) == 5);

    auto personal = *away.save.sheet;
    personal.values[133] = 0;
    personal.words.push_back(word);
    away.game.ReportCharacter(guestId, second, personal);
    Frame(4);
    CHECK(home.save.sheet->values.at(133) == 1);
    CHECK(home.save.sheet->words.empty());
    host.Leave(ben);
    guests.erase(ben);
    Story({Award::RemoveFromFaction, title});
    Story({Award::UnlockWord, word + 1});
    Frame(10);
    const auto bytes = host.SavingRecords();
    REQUIRE(bytes);
    const auto saved = ReadRecords(*bytes);
    REQUIRE(saved);
    REQUIRE(saved->rewards.size() == 9);

    RewardGames reopened;
    reopened.home.profile.sheet = home.save.sheet;
    reopened.home.native.learned = home.native.learned; // The host's .ess retains learned words.
    reopened.Start(&*saved);
    reopened.away.profile.lastWorld = saved->story;
    reopened.away.profile.receivedThrough = 999; // Never trust the local file's cursor.
    reopened.Join(reopened.away);
    reopened.Frame(12);
    const auto returned = reopened.host.PlayingCharacter(ben);
    REQUIRE(returned);
    CHECK(returned->receivedThrough == 9);
    CHECK(returned->sheet->values.at(133) == 0);
    CHECK(reopened.away.save.talents.unlockWords == std::vector<uint32_t>{word});
    CHECK(returned->sheet->words == std::vector<uint32_t>{word, word + 1});
    CHECK(returned->bag.at(StackKey{token}) == 5);
    CHECK(reopened.away.native.applied ==
          std::vector<StoryReward>{{Award::RemoveFromFaction, title}, {Award::UnlockWord, word + 1}});
    CHECK(reopened.home.native.applied.empty());
}

TEST_CASE_METHOD(RewardGames, "A delayed VM completion and unavailable sheet never repeat or skip over a gain",
                 "[rewards][req:party/the-partys:R3][req:general/arriving-later:R3]")
{
    Start();
    Join(away);
    away.native.ready = false;
    Story(soul);
    Frame(4);
    REQUIRE(host.Grant({kGold, 9}));
    Frame(4);
    CHECK(away.native.applied.empty());
    away.native.ready = true;
    away.native.deferred = true;
    now += 1000;
    Frame(3);
    REQUIRE(away.native.returning);
    REQUIRE(away.save.sheet);
    away.game.ReportCharacter(guestId, second, *away.save.sheet);
    Frame(3);
    const auto before = host.PlayingCharacter(ben);
    REQUIRE(before);
    CHECK(before->receivedThrough == 0);
    CHECK(before->sheet->values.at(133) == 0);
    CHECK_FALSE(before->bag.contains(goldStack));
    away.native.readable = false;
    away.native.returning->store(true);
    Frame(4);
    CHECK(host.PlayingCharacter(ben) == before);
    away.native.readable = true;
    now += 250;
    Frame(12);
    const auto after = host.PlayingCharacter(ben);
    REQUIRE(after);
    CHECK(after->receivedThrough == 2);
    CHECK(after->sheet->values.at(133) == 1);
    CHECK(after->bag.at(goldStack) == 9);
    CHECK(away.native.applied == std::vector{soul});
}

TEST_CASE_METHOD(RewardGames, "Leaving during a native grant preserves the last confirmed sheet and its matching count",
                 "[rewards][req:party/the-partys:R2][req:general/arriving-later:R3]")
{
    Start();
    Join(away);
    away.native.deferred = true;
    Story({.kind = Award::AddPerkPoints, .count = 2});
    Frame(5);
    REQUIRE(away.native.returning);
    REQUIRE(away.save.sheet->perkPoints == 2);
    host.Leave(ben);
    guests.erase(ben);
    away.native.returning->store(true);
    Frame(8);
    const auto saved = host.SavePoint();
    REQUIRE(saved);
    const auto offline = host.SavedCharacters(202);
    REQUIRE(offline.size() == 1);
    CHECK(offline.front().sheet->perkPoints == 0);
    CHECK(offline.front().receivedThrough == 0);

    RewardGames returning;
    returning.home.profile.sheet = home.save.sheet;
    returning.Start(&*saved);
    returning.away.profile.lastWorld = saved->story;
    returning.away.profile.sheet = away.save.sheet;
    returning.Join(returning.away);
    const auto restored = returning.host.PlayingCharacter(ben);
    REQUIRE(restored);
    CHECK(restored->receivedThrough == 1);
    CHECK(restored->sheet->perkPoints == 2);
    CHECK(returning.away.native.quiet == std::vector{true});
}

TEST_CASE_METHOD(RewardGames, "A refused reward and a refused persuasion stop retrying without blocking later credits",
                 "[rewards][req:party/the-partys:R2][req:party/each-players-own:R5]")
{
    Start();
    Join(away);
    away.native.available = false;
    away.native.ready = false;
    Story(soul);
    host.ScriptInput()->Granted({{.kind = Award::AdvanceSkill, .amount = 4.f, .name = "Speechcraft"}, ben, second});
    Frame(40);
    CHECK(away.native.attempts == 0);
    away.native.available = true;
    Frame(40);
    CHECK(away.native.attempts == 6);
    CHECK(away.native.warnings == std::vector{RewardProblem::Refused, RewardProblem::Refused});
    REQUIRE(host.PlayingCharacter(ben)->receivedThrough == 1);
    CHECK(host.PlayingCharacter(ben)->sheet->values.at(133) == 0);
    away.native.ready = true;
    Story({Award::AddPerk, perk});
    Frame(8);
    CHECK(host.PlayingCharacter(ben)->receivedThrough == 2);
    CHECK(host.PlayingCharacter(ben)->sheet->perks.contains(perk));
    CHECK(host.SavingRecords());
}

TEST_CASE_METHOD(RewardGames, "A stuck removal reports the spell still present and a late VM return never repeats XP",
                 "[rewards][req:party/the-partys:R2][req:party/the-partys:R3]")
{
    Start();
    Join(away);
    away.native.keepSpell = true;
    Story({Award::AddSpell, power});
    Story({Award::RemoveSpell, power});
    Frame(40);
    REQUIRE(host.PlayingCharacter(ben)->receivedThrough == 2);
    CHECK(host.PlayingCharacter(ben)->sheet->spells == std::vector{power});
    CHECK(away.native.warnings == std::vector{RewardProblem::StillPresent});

    away.native.deferred = true;
    Story({.kind = Award::AdvanceSkill, .amount = 8, .name = "OneHanded"});
    Frame(3);
    REQUIRE(away.native.returning);
    now += 5000;
    Frame(3);
    away.native.returning->store(true);
    Frame(3);
    CHECK(away.native.warnings == std::vector{RewardProblem::StillPresent, RewardProblem::NoCompletion});
    CHECK(away.native.attempts == 3);
    CHECK(host.PlayingCharacter(ben)->sheet->skills[0].experience == 8);
    CHECK(host.PlayingCharacter(ben)->receivedThrough == 3);
}

TEST_CASE_METHOD(RewardGames, "An unreadable sheet releases host saves and the next guest checkpoint confirms the gain",
                 "[rewards][req:party/the-partys:R3][req:general/arriving-later:R3]")
{
    Start();
    Join(away);
    FakePlay native(away.save, away.profile.account);
    Progress progress;
    progress.Start(world, away.profile, native.ProgressRevision());
    REQUIRE(progress.Capture(away.game, native, false, now, ProgressBoundary::Playing) == ProgressResult::Ready);
    REQUIRE(native.progressReads == 1);
    home.native.readable = away.native.readable = false;
    Story(soul);
    Frame(50);
    CHECK(home.native.reads == 3);
    CHECK(away.native.reads == 3);
    CHECK(home.native.warnings == std::vector{RewardProblem::HostUnreadable});
    CHECK(away.native.warnings == std::vector{RewardProblem::Unreadable});
    CHECK(host.SavingRecords());
    REQUIRE(away.game.NeedsRewardSheet());
    REQUIRE(host.PlayingCharacter(ben)->receivedThrough == 0);
    REQUIRE(progress.Capture(away.game, native, false, now, ProgressBoundary::Playing) == ProgressResult::Ready);
    CHECK(native.progressReads == 2);
    Frame(4);
    CHECK_FALSE(away.game.NeedsRewardSheet());
    CHECK(host.PlayingCharacter(ben)->sheet->values.at(133) == 1);
    CHECK(host.PlayingCharacter(ben)->receivedThrough == 1);
    CHECK(away.native.attempts == 1);
}

TEST_CASE_METHOD(RewardGames, "A late arrival confirms long runs in order with one sheet per bounded batch",
                 "[rewards][req:party/the-partys:R2][req:general/arriving-later:R3]")
{
    Start();
    for (int i = 0; i < 130; ++i)
        Story({.kind = Award::AddPerkPoints, .count = 1});
    Frame(5);
    REQUIRE(host.StoryRewardCount() == 130);
    away.profile.sheet->base.assign(32768, 'x');
    Join(away);
    Frame(300);
    const auto current = host.PlayingCharacter(ben);
    REQUIRE(current);
    REQUIRE(current->receivedThrough == 130);
    CHECK(current->sheet->perkPoints == 130);
    CHECK(away.native.applied == home.native.applied);
    CHECK(away.native.reads == 3);
    REQUIRE(away.sheetBytes.size() == 3);
    CAPTURE(current->receivedThrough, away.sheetBytes);
    CHECK(away.sheetBytes.front() > 32768);
    CHECK(away.sheetBytes.back() < 65536);
}

TEST_CASE_METHOD(RewardGames, "A speaker's persuasion and a body effect stay personal",
                 "[rewards][req:party/each-players-own:R5][req:party/each-players-own:R6]")
{
    Start();
    Join(away);
    const ScriptInvocation local{host.ScriptInput()->View(), {world, {{}, {}, ana, first}}};
    const StoryReward speech{.kind = Award::AdvanceSkill, .amount = 10, .name = "Speechcraft"};
    const StoryReward health{.kind = Award::ModActorValue, .amount = 10, .name = "Health"};
    REQUIRE(home.native.Apply(speech, false, std::make_shared<std::atomic_bool>(false)));
    REQUIRE(home.native.Apply(health, false, std::make_shared<std::atomic_bool>(false)));
    CHECK_FALSE(local.PlanAward({.self = 0x14, .script = "FavorDialogueScript", .function = "Persuade"}, speech).grant);
    CHECK_FALSE(local.PlanAward({.self = 0x14, .body = true}, health).grant);
    Frame(10);
    CHECK(home.save.sheet->skills[11].experience == 10);
    CHECK(home.save.sheet->permanent.at(24) == 110);
    CHECK(away.save.sheet->skills[11].experience == 0);
    CHECK(away.save.sheet->permanent.at(24) == 100);
    CHECK(away.native.applied.empty());
    CHECK(host.StoryRewardCount() == 0);
}

TEST_CASE_METHOD(RewardGames, "A returning character gets story spells granted and removed while it was away",
                 "[records][rewards][join][dragonborn][story-spells][req:features/session:R2][req:party/the-partys:R2]")
{
    constexpr uint32_t familiar = 0x12FCD, beast = 0x92C48;
    away.profile.sheet->spells = {familiar};
    away.profile.sheet->permanent[32] = away.profile.sheet->values[32] = 350;
    Start();
    Join(away);
    Story({.kind = Award::ModActorValue, .amount = 10, .name = "CarryWeight"});
    Frame(12);
    const auto earned = host.PlayingCharacter(ben);
    REQUIRE(earned);
    REQUIRE(earned->sheet->permanent.at(32) == 360);
    host.Leave(ben);
    guests.erase(ben);
    Story({Award::AddSpell, beast});
    Story({.kind = Award::ModActorValue, .amount = 3, .name = "CarryWeight"});
    Frame(12);

    RewardPlayer back{cy, third, guestId, 202};
    back.profile.lastWorld = earned->lastWorld;
    Join(back);
    REQUIRE(back.save.sheet);
    CHECK(back.save.sheet->spells == std::vector<uint32_t>{familiar, beast});
    CHECK(back.save.sheet->permanent.at(32) == 363);
    CHECK(home.save.sheet->permanent.at(32) == 313);
    host.Leave(cy);
    guests.erase(cy);
    Story({Award::RemoveSpell, beast});
    Frame(12);
    const auto bytes = host.SavingRecords();
    REQUIRE(bytes);
    const auto saved = ReadRecords(*bytes);
    REQUIRE(saved);
    for (size_t length = 0; length < bytes->size(); ++length)
        REQUIRE_FALSE(ReadRecords(std::string_view(*bytes).substr(0, length)));
    RewardGames reopened;
    reopened.Start(&*saved);
    reopened.away.profile.lastWorld = saved->story;
    reopened.Join(reopened.away);
    CHECK(reopened.away.save.sheet->spells == std::vector<uint32_t>{familiar});
    CHECK(reopened.away.save.sheet->permanent.at(32) == 363);
    CHECK(reopened.away.native.applied == std::vector<StoryReward>{{Award::RemoveSpell, beast}});
}

TEST_CASE_METHOD(RewardGames, "Arrivals keep their own purses and catch up only on story gold",
                 "[purse][join][req:party/the-partys:R5][req:party/the-partys:R2]")
{
    RewardPlayer other{cy, third, CharacterId{0x1111222233334444}, 303};
    home.bag.bag[goldStack] = home.profile.bag[goldStack] = 300;
    away.profile.bag[goldStack] = 999;
    other.profile.bag[goldStack] = 77;
    Start();
    Join(away);
    CHECK(home.bag.bag.at(goldStack) == 300);
    CHECK(away.bag.bag.at(goldStack) == 999);
    away.bag.bag[goldStack] += 50;
    away.game.Items().StackChanged(kGold);
    Frame(8);
    CHECK(host.HostItems()->CountItem(ana, kGold) == 300);
    CHECK(host.HostItems()->CountItem(ben, kGold) == 1049);
    REQUIRE(host.Grant({kGold, 25}));
    Frame(10);
    Join(other);
    Frame(10);
    CHECK(home.bag.bag.at(goldStack) == 325);
    CHECK(away.bag.bag.at(goldStack) == 1074);
    CHECK(other.bag.bag.at(goldStack) == 102);
    for (const auto* peer : {&home, &away, &other})
        CHECK(host.HostItems()->CountItem(peer->seat, kGold) == peer->bag.bag.at(goldStack));
}

TEST_CASE_METHOD(RewardGames, "A guest removing untouched base-container items updates the host record",
                 "[purse][join][req:party/each-players-own:R3][req:party/the-partys:R5]")
{
    const StackKey dagger{ItemId{0x1397E}};
    home.bag.bag[goldStack] = home.profile.bag[goldStack] = 140;
    home.bag.bag[dagger] = home.profile.bag[dagger] = 1;
    away.profile.bag[goldStack] = 140;
    away.profile.bag[dagger] = 1;
    Start();
    Join(away);
    REQUIRE(host.HostItems()->CountItem(ben, kGold) == 140);
    REQUIRE(host.HostItems()->CountItem(ben, dagger.base) == 1);

    // Downstream coverage of what follows the 16059 removal notice (RunItemRemoval is unit-tested
    // in item_removal_call_tests.cpp): once GameInput::changed receives the removed base items,
    // the guest reconciles its bag and updates the host's record.
    away.bag.bag.erase(goldStack);
    away.bag.bag.erase(dagger);
    GameInput input;
    input.playing = true;
    input.changed.Post(kGold);
    input.changed.Post(dagger.base);
    input.Deliver(away.game, true);
    Frame(8);

    CHECK(host.HostItems()->CountItem(ben, kGold) == 0);
    CHECK(host.HostItems()->CountItem(ben, dagger.base) == 0);
    CHECK(host.HostItems()->CountItem(ana, kGold) == 140);
    CHECK(host.HostItems()->CountItem(ana, dagger.base) == 1);
}

TEST_CASE_METHOD(RewardGames, "A console bribe count travels only in the guest's own misc stats",
                 "[world][console][req:features/tools:E2][req:party/each-players-own:R2]")
{
    using namespace std::string_literals;
    Start();
    Join(away);
    const auto command = ConsoleEdit("ModPCMiscStat", "modpcmiscstat \"Bribes\" 3", 0);
    REQUIRE_FALSE(command);
    // 22207 ran here. The save reader exposes one misc-stat name, its category byte and its value.
    const auto bribes = "\x01\0\0\0\x06\0Bribes\0\x03\0\0\0"s;
    away.save.sheet->personal.globals[kMiscStats] = bribes;
    away.game.ReportCharacter(guestId, second, *away.save.sheet);
    Frame(30);
    const auto saved = host.PlayingCharacter(ben);
    REQUIRE(saved);
    REQUIRE(saved->sheet);
    CHECK(saved->sheet->personal.globals.at(kMiscStats) == bribes);
    CHECK(away.save.sheet->personal.globals.at(kMiscStats) == bribes);
    CHECK_FALSE(home.save.sheet->personal.globals.contains(kMiscStats));
}

TEST_CASE_METHOD(RewardGames, "Teaching and unlocking a word in the guest console never grant it to the host",
                 "[world][console][req:features/tools:E2][req:features/tools:R6]")
{
    Start();
    Join(away);
    REQUIRE_FALSE(ConsoleEdit("TeachWord", "player.teachword 13E22", 0x14));
    REQUIRE(away.native.Apply({Award::TeachWord, word}, false, std::make_shared<std::atomic_bool>(false)));
    REQUIRE_FALSE(ConsoleEdit("UnlockWord", "player.unlockword 13E22", 0x14));
    REQUIRE(away.native.Apply({Award::UnlockWord, word}, false, std::make_shared<std::atomic_bool>(false)));
    away.game.ReportCharacter(guestId, second, *away.save.sheet);
    Frame(30);
    CHECK(away.native.learned.contains(word));
    CHECK(away.save.sheet->words == std::vector{word});
    const auto saved = host.PlayingCharacter(ben);
    REQUIRE(saved);
    REQUIRE(saved->sheet);
    CHECK(saved->sheet->words == std::vector{word});
    CHECK_FALSE(home.native.learned.contains(word));
    CHECK(home.save.sheet->words.empty());
    CHECK(home.native.applied.empty());
}

TEST_CASE_METHOD(RewardGames, "A reward report becomes the baseline for the next guest field change",
                 "[rewards][progress][scripts][req:party/each-players-own:R9]")
{
    Start();
    away.profile.sheet->personal.scripts[100].fields = {{"needs", "stage", FieldKind::Integer, 1}};
    Join(away);
    FakePlay native(away.save, away.profile.account);
    Progress progress;
    progress.Start(world, away.profile, native.ProgressRevision());
    const auto capture = [&] {
        REQUIRE(progress.Capture(away.game, native, false, now, ProgressBoundary::Playing) == ProgressResult::Ready);
    };
    capture();
    auto& stage = away.save.sheet->personal.scripts.at(100).fields.front().bits;
    stage = 2;
    now += 9800;
    Story(soul);
    Frame(12);
    const auto reported = [&] {
        return host.PlayingCharacter(ben)->sheet->personal.scripts.at(100).fields.front().bits;
    };
    REQUIRE(reported() == 2);
    capture(); // Observe the completed report before deciding whether another check is due.
    CHECK(native.scriptReads == 0);
    stage = 1;
    now += 10000;
    capture();
    Frame(4);
    CHECK(reported() == 1);
    CHECK(host.PlayingCharacter(ben)->sheet->values.at(133) == 1);
    CHECK(native.scriptReads == 1);
    CHECK(native.progressReads == 1);
    CHECK(native.writes == 1);
}

TEST_CASE_METHOD(RewardGames, "A refused personal row gets one full repair even if its value never changes again",
                 "[records][rewards][scripts][progress][req:party/each-players-own:R9]")
{
    Start();
    away.profile.sheet->personal.scripts[100].fields = {{"needs", "stage", FieldKind::Integer, 1}};
    Join(away);
    FakePlay native(away.save, away.profile.account);
    Progress progress;
    progress.Start(world, away.profile, native.ProgressRevision());
    const auto capture = [&] { return progress.Capture(away.game, native, false, now, ProgressBoundary::Playing); };
    REQUIRE(capture() == ProgressResult::Ready);

    // An earlier full report left the host with a different layout.
    auto older = *away.save.sheet;
    older.personal.scripts.at(100).fields.front().name = "old";
    away.game.ReportCharacter(guestId, second, older);
    Frame(3);
    const auto rows = [&] { return host.PlayingCharacter(ben)->sheet->personal.scripts; };
    REQUIRE(rows() == older.personal.scripts);
    const auto full = away.sheetBytes.size();

    auto& scripts = away.save.sheet->personal.scripts;
    scripts.at(100).fields.front().bits = 2;
    now += 10000;
    REQUIRE(capture() == ProgressResult::Ready);
    Frame(3);
    CHECK(rows() == older.personal.scripts);
    CHECK(host.ScriptInput()->PersonalStatus().refusedFields == 1);
    CHECK(away.sheetBytes.size() == full);
    CHECK(native.progressReads == 1);
    SECTION("No other event prompts a checkpoint")
    {
        REQUIRE(capture() == ProgressResult::Ready);
    }
    SECTION("An omitted binding falls back to the refused row")
    {
        const auto expected = scripts;
        scripts.clear();
        REQUIRE(capture() == ProgressResult::Ready);
        scripts = expected;
    }
    SECTION("Another full checkpoint answers the request before the next capture")
    {
        away.game.ReportCharacter(guestId, second, *away.save.sheet);
        REQUIRE(capture() == ProgressResult::Ready);
        CHECK(native.progressReads == 1);
    }
    SECTION("The first read was busy")
    {
        native.readable = false;
        CHECK(capture() == ProgressResult::Unavailable);
        const auto reads = native.progressReads;
        native.readable = true;
        now += 249;
        static_cast<void>(capture());
        CHECK(native.progressReads == reads);
        ++now;
        REQUIRE(capture() == ProgressResult::Ready);
    }
    SECTION("Continued read failures stop after three attempts")
    {
        native.readable = false;
        for (int i = 0; i < 10; ++i)
        {
            static_cast<void>(capture());
            now += 250;
        }
        CHECK(native.progressReads == 4);
        CHECK(away.sheetBytes.size() == full);
        return;
    }
    Frame(5);
    CHECK(rows() == scripts);
    CHECK(away.sheetBytes.size() == full + 1);
    CHECK(away.native.applied.empty());
    CHECK(native.writes == 1);
    now += 10000;
    REQUIRE(capture() == ProgressResult::Ready);
    Frame(5);
    CHECK(away.sheetBytes.size() == full + 1);
    CHECK(host.ScriptInput()->PersonalStatus().refusedFields == 1);
    CHECK(native.writes == 1);
}

TEST_CASE_METHOD(RewardGames, "A pending reward covers a refused row unless its marked sheet omits the quest",
                 "[rewards][progress][scripts][req:party/each-players-own:R9][req:party/the-partys:R2]")
{
    Start();
    away.profile.sheet->personal.scripts[100].fields = {{"needs", "stage", FieldKind::Integer, 1}};
    Join(away);
    FakePlay native(away.save, away.profile.account);
    Progress progress;
    progress.Start(world, away.profile, native.ProgressRevision());
    const auto capture = [&] {
        REQUIRE(progress.Capture(away.game, native, false, now, ProgressBoundary::Playing) == ProgressResult::Ready);
    };
    capture();
    const auto full = away.sheetBytes.size();
    now += 10000;
    away.native.deferred = true;
    Story(soul);
    Frame(4);
    REQUIRE(away.native.returning);
    away.save.sheet->personal.scripts.at(100).fields.front().bits = 2;
    capture();
    Frame(3);
    REQUIRE(host.ScriptInput()->PersonalStatus().refusedFields == 1);
    capture();
    Frame(3);
    CHECK(away.sheetBytes.size() == full);
    CHECK(host.PlayingCharacter(ben)->receivedThrough == 0);
    CHECK(host.PlayingCharacter(ben)->sheet->personal.scripts.at(100).fields.front().bits == 1);

    const auto expected = away.save.sheet->personal.scripts;
    const bool busy = GENERATE(false, true);
    if (busy)
        away.save.sheet->personal.scripts.clear();
    away.native.returning->store(true);
    Frame(6);
    REQUIRE(host.PlayingCharacter(ben)->receivedThrough == 1);
    REQUIRE(away.sheetBytes.size() == full + 1);
    capture();
    Frame(3);
    // Only an omitted binding needs a follow-up. A full read also sees the newly earned soul.
    CHECK(away.sheetBytes.size() == full + (busy ? 2 : 1));
    CHECK(host.PlayingCharacter(ben)->receivedThrough == 1);
    CHECK(host.PlayingCharacter(ben)->sheet->personal.scripts == expected);
    CHECK(away.native.applied == std::vector{soul});
    CHECK(native.progressReads == (busy ? 2 : 1));
    CHECK(native.writes == (busy ? 2 : 1));
    capture();
    Frame(3);
    CHECK(away.sheetBytes.size() == full + (busy ? 2 : 1));
}

TEST_CASE_METHOD(RewardGames, "Only an active guest answers a request for its own character and current life",
                 "[progress][scripts][req:party/each-players-own:R9]")
{
    Start();
    Join(away);
    FakePlay native(away.save, away.profile.account);
    Progress progress;
    progress.Start(world, away.profile, native.ProgressRevision());
    const auto capture = [&] {
        REQUIRE(progress.Capture(away.game, native, false, now, ProgressBoundary::Playing) == ProgressResult::Ready);
    };
    capture();
    const auto full = away.sheetBytes.size();
    Session sender(world, ana, ana);
    REQUIRE(sender.Admit(ana));
    REQUIRE(sender.Admit(ben));
    const auto request = [&](CharacterId id, ActorLife body) {
        HostOutput(sender).SendTo(ben, MessageFrom<NotifySheetRequest>({id, body}));
        for (auto& packet : sender.Outgoing())
            away.game.Bind(ana).Receive(std::move(packet.bytes));
        Frame(2);
    };
    request(hostId, second);
    capture();
    request(guestId, {second.actor, LifeId{99}});
    capture();
    Frame(2);
    CHECK(native.progressReads == 1);
    CHECK(away.sheetBytes.size() == full);

    request(guestId, second);
    now += 10000;
    SECTION("A closed game consumes neither a repair read nor a sample")
    {
        away.game.WaitForEntry();
        REQUIRE_FALSE(away.game.AcceptingInput());
        capture();
        CHECK(native.progressReads == 1);
    }
    SECTION("An open game reuses the repair read for the sample")
    {
        capture();
        Frame(3);
        CHECK(native.progressReads == 2);
        CHECK(away.sheetBytes.size() == full + 1);
    }
    CHECK(native.scriptReads == 0);
    CHECK(native.writes == 1);
    CHECK(away.native.applied.empty());
}

TEST_CASE("A completed quest stat survives a host save and rejoin without a later character report",
          "[scripts][player-stats][records][req:party/each-players-own:R2]")
{
    using namespace std::string_literals;
    FakeScripts home, away;
    RewardGames games(nullptr, nullptr, &away, &home);
    games.Start();
    games.Join(games.away);
    const auto previous = games.host.SavingRecords();
    REQUIRE(previous);
    const ScriptCause deed{world, {{}, {}, ben, second}};
    const auto vm = games.host.ScriptInput();
    away.miscStats = "\x01\0\0\0\x06\0Bribes\0\x03\0\0\0"s;
    away.delayStat = true;
    REQUIRE(vm->WaitForStat({91, 121, 4}, deed, {StatKind::Increment, "Bribes", 3}) == ScriptPost::Queued);
    CHECK_FALSE(games.host.SavingRecords());
    games.Frame(5);
    REQUIRE(away.delayed);
    CHECK_FALSE(games.host.SavingRecords());
    away.delayed->done = true;
    games.Frame(5);
    REQUIRE(home.numberReturns.size() == 1);
    CHECK(games.host.StoryRewardCount() == 0);
    const auto saved = games.host.SavingRecords();
    REQUIRE(saved);
    REQUIRE(saved != previous);
    const auto expected = away.miscStats;
    // A refused call and a bad capture both return no usable checkpoint. Count each only once.
    away.delayStat = false;
    const auto attempt = [&] {
        REQUIRE(vm->WaitForStat({92, 122, 4}, deed, {StatKind::Increment, "Bribes", -1}) == ScriptPost::Queued);
        games.Frame(5);
    };
    away.refuseStat = true;
    attempt();
    REQUIRE(home.numberReturns.size() == 2);
    CHECK_FALSE(home.numberReturns.back().second);
    CHECK(away.stats.at("Bribes") == 3);
    CHECK(vm->PersonalStatus().Count(BodyDrop::Stat) == 1);
    CHECK(games.away.game.ScriptInput()->PersonalStatus().Count(BodyDrop::Stat) == 0);

    away.refuseStat = false;
    for (const auto* unreadable : {"truncated", ""})
    {
        away.miscStats = unreadable;
        attempt();
    }
    CHECK(home.numberReturns.size() == 4);
    CHECK(vm->PersonalStatus().Count(BodyDrop::Stat) == 3);
    CHECK(away.warnings.empty());
    CHECK(home.warnings == std::vector{BodyDrop::Stat});
    CHECK(games.host.SavingRecords() == saved);

    const auto records = ReadRecords(*saved);
    REQUIRE(records);
    RewardGames back;
    back.Start(&*records);
    back.away.profile.lastWorld = records->story;
    back.Join(back.away);
    REQUIRE(back.away.save.sheet);
    CHECK(back.away.save.sheet->personal.globals.at(kMiscStats) == expected);
    REQUIRE(back.home.save.sheet);
    CHECK_FALSE(back.home.save.sheet->personal.globals.contains(kMiscStats));
}
