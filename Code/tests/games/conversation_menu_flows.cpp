#include <death/rules/Equipment.h>
#include <dialogue/rules/Intercept.h>
#include <fake/ConversationGames.h>
#include <fake/FakeScripts.h>
#include <fake/RewardGames.h>
#include <string>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(ConversationGames, "The mirror arms one click even without a local voice",
                 "[dialogue][dialogue-race][req:features/dialogue:R5]")
{
    guest.menu.localTopics = {{{99, 98, 97, "Stale top-level"}}};
    guest.Ask();
    Frame();
    const auto mirrored = guest.menu.drawn;
    REQUIRE(mirrored.size() == 2);
    guest.menu.screen.highlight = 1;
    guest.menu.Elapse(375);
    SECTION("No local line")
    {
    }
    SECTION("A local line ends inside the lock")
    {
        guest.menu.VoiceEnded();
        CHECK(guest.menu.drawn == mirrored);
    }
    guest.menu.Elapse(374);
    CHECK_FALSE(guest.Click());
    guest.menu.Elapse(1);
    SECTION("A local line ends after the lock")
    {
        guest.menu.VoiceEnded();
        CHECK(guest.menu.drawn == mirrored);
    }
    SECTION("A new INFO for the same wording keeps the armed drawing")
    {
        home.menu.reading.lines[1].line.info = 90;
        Frame();
        CHECK(guest.menu.refills == 1);
        CHECK(guest.menu.screen.highlight == 1);
    }
    const auto info = home.menu.reading.lines[1].line.info;
    REQUIRE(guest.Click());
    CHECK_FALSE(guest.Click());
    CHECK_FALSE(guest.menu.screen.highlight);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.menu.picks.front().info == info);
    CHECK_FALSE(guest.Click());
}

TEST_CASE_METHOD(ConversationGames, "A changed row refills the movie and two clicks spend only one turn",
                 "[dialogue][dialogue-race][req:features/dialogue:R5]")
{
    home.Ask();
    guest.Ask();
    Frame();
    SECTION("The next INFO changes the words")
    {
        home.menu.reading.lines.back().line.text = "Sell";
    }
    SECTION("The next INFO changes the grey state")
    {
        home.menu.reading.lines.back().line.neverSaid = true;
    }
    guest.menu.Elapse(750);
    Frame();
    CHECK(guest.menu.refills == 2);
    CHECK_FALSE(guest.Click());
    const auto same = home.menu.reading.lines;
    home.menu.Elapse(750);
    guest.menu.Elapse(750);
    const auto spent = MakeVote(guest.Current(), second, DialogueAction::Pick, 1);
    REQUIRE(home.Click());
    REQUIRE(guest.Click(1));
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(guest.menu.answer == "Work?");
    CHECK(home.menu.drawn.empty());
    CHECK(guest.menu.drawn.empty());

    home.menu.reading.lines = same;
    Frame();
    guest.game.Conversations().Vote(spent);
    Frame();
    CHECK(home.menu.picks.size() == 1);
    REQUIRE(home.menu.drawn == guest.menu.drawn);
    REQUIRE(guest.menu.drawn.size() == 2);
    guest.menu.Elapse(750);
    REQUIRE(guest.Click(1));
    Frame();
    CHECK(home.menu.picks.size() == 2);
}

TEST_CASE_METHOD(ConversationGames, "A trader returns to the current list after each personal menu",
                 "[dialogue][barter][req:features/dialogue:R5][req:features/dialogue:E12]")
{
    const auto rows = home.menu.reading.lines;
    for (int visit = 1; visit <= 2; ++visit)
    {
        home.menu.reading.lines = rows;
        guest.Ask();
        Frame();
        guest.Press(DialogueAction::Pick, 1);
        Frame();
        REQUIRE(home.menu.picks.size() == static_cast<size_t>(visit));
        guest.menu.screen.otherMenu = true;
        Frame();
        REQUIRE_FALSE(guest.menu.screen.open);
        home.menu.reading.lines = {{ben, {31, 34, 12, "More?"}}};
        Frame();
        CHECK(guest.menu.drawn.empty());
        CHECK(guest.menu.screen.otherMenu);
        CHECK(guest.menu.closes == 0);
        CHECK(home.menu.reading.active);
        guest.menu.screen.otherMenu = false;
        Frame();
        REQUIRE(guest.menu.drawn.size() == 1);
        CHECK(guest.menu.drawn.front().line.topic == 31);
        CHECK(home.menu.starts.size() == static_cast<size_t>(visit));
        guest.Press(DialogueAction::Leave);
        Frame();
        CHECK_FALSE(home.menu.reading.active);
        CHECK_FALSE(guest.menu.screen.open);
    }
}

TEST_CASE_METHOD(ConversationGames, "A trainer's menu stays open for its lesson and returns to the current list",
                 "[dialogue][training][req:features/dialogue:R5][req:party/each-players-own:R4]")
{
    auto& pupil = GENERATE(false, true) ? home : guest;
    pupil.Ask();
    Frame();
    pupil.Press(DialogueAction::Pick);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    pupil.menu.screen.otherMenu = pupil.menu.screen.training = true;
    Frame();
    CHECK(pupil.menu.screen.training);
    const auto refills = pupil.menu.refills;
    home.menu.reading.lines = {{pupil.id, {31, 34, 12, "More?"}}};
    Frame();
    CHECK(pupil.menu.screen.training);
    CHECK(pupil.menu.refills == refills); // A list drawn now would take the lesson's keys.
    SECTION("The pupil closes it")
    {
        pupil.menu.screen.otherMenu = pupil.menu.screen.training = false;
        Frame();
        REQUIRE(pupil.menu.drawn.size() == 1);
        CHECK(pupil.menu.drawn.front().line.topic == 31);
        CHECK(home.menu.starts.size() == 1);
    }
    SECTION("The conversation ends under it")
    {
        home.menu.reading.active = false;
        Frame();
        CHECK_FALSE(pupil.menu.screen.training);
        CHECK_FALSE(pupil.menu.screen.open);
    }
}

TEST_CASE_METHOD(ConversationGames, "A private alternative on the same topic refuses only the wrong picker",
                 "[dialogue][req:features/dialogue:R3][req:features/dialogue:R4][req:general/own-game-first:R2]")
{
    home.menu.reading.lines.push_back({ana, {20, 24, 22, "My favour"}});
    home.Ask();
    guest.Ask();
    Frame();
    REQUIRE(home.menu.drawn.size() == 3);
    CHECK(home.menu.drawn == guest.menu.drawn);
    CHECK(home.menu.drawn[0].line.text == "Work?");
    CHECK(home.menu.drawn[1].line.text == "Trade [Ria]");
    CHECK(home.menu.drawn[2].line.text.starts_with("My favour ["));
    guest.Press(DialogueAction::Highlight, 2);
    Frame();
    guest.menu.Elapse(750);
    REQUIRE(guest.Click(2));
    Frame();
    CHECK(home.menu.picks.empty());
    CHECK(home.menu.drawn == guest.menu.drawn);
    CHECK(guest.menu.screen.highlight == 2);
    CHECK(host.Tools().DrainChat().empty());
    const auto refusal = guest.game.Tools().DrainChat();
    REQUIRE(refusal.size() == 1);
    CHECK(refusal.front().text == "Only the named player can say that.");
    home.Press(DialogueAction::Pick, 2);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.menu.picks.front().info == 24);
    CHECK(home.menu.picks.front().player == ana);
}

TEST_CASE_METHOD(ConversationGames, "Everyone sees the guest's words once and a new participant gets the second list",
                 "[dialogue][join][req:features/dialogue:R1][req:features/dialogue:R6]")
{
    JoinThird();
    guest.Ask();
    Frame();
    guest.Press(DialogueAction::Pick);
    Frame();
    for (auto* side : {&home, &guest, &witness})
        CHECK(side->game.Tools().DrainChat() == std::vector<ChatLine>{{ben, "Ria", "Work?"}});
    CHECK_FALSE(witness.menu.screen.open);
    home.menu.reading.lines = {{cy, {51, 52, 12, "Yes"}}};
    Frame();
    witness.Ask();
    Frame();
    REQUIRE(witness.menu.drawn == guest.menu.drawn);
    REQUIRE(witness.menu.drawn.size() == 1);
    CHECK(witness.menu.drawn.front().line.topic == 51);
    witness.Press(DialogueAction::Pick);
    Frame();
    REQUIRE(home.menu.picks.size() == 2);
    CHECK(home.menu.picks.back().player == cy);
    CHECK(home.menu.starts.size() == 1);
    home.menu.reading.active = false;
    Frame();
    CHECK_FALSE(guest.menu.screen.open);
    CHECK_FALSE(witness.menu.screen.open);
}

TEST_CASE("Only the chosen line drives the guard's gesture and idle stop on its copy",
          "[dialogue][animation][req:features/dialogue:R5][req:features/animation:R3]")
{
    FakeConversation talk, mirror;
    PlaybackGames games(&talk, &mirror);
    games.Start();
    auto point = Loop();
    point.state = "MotionDrivenDialogue";
    games.Point(point);
    auto cursor = point.next;
    talk.onSay = [&](const LineCause& line) {
        // The engine's action query made no graph call. Only the performed event enters the recorder.
        auto gesture = line.topic == 10 ? Event(66) : Event(67);
        gesture.variables.words = {line.topic == 10 ? 0x10DEB8U : 0x7F8E4U};
        games.home.Emit(source, {cursor, {gesture, StepAt(925 + 10 * cursor.update)}});
        cursor.operation += 2;
        ++cursor.update;
    };
    games.guest.Conversations().Vote({DialogueAction::Talk, second, guard});
    games.Frames(6);
    REQUIRE(mirror.screen.open);
    CHECK_FALSE(talk.screen.open);
    CHECK(games.away.events.empty());
    const auto pick = [&] {
        games.guest.Conversations().Vote(MakeVote(games.guest.Conversations().Current(), second, DialogueAction::Pick));
        games.now += 200;
        games.Frames(7);
    };
    pick();
    REQUIRE(games.away.events.size() == 1);
    CHECK(games.away.events.front().first == 66);
    CHECK(games.away.events.front().second.words == std::vector<uint32_t>{0x10DEB8});
    // The local clip can already have finished when the owner's stop arrives.
    games.away.graphs.at(guard.actor).state = point.state;
    talk.reading.lines = {{ben, {12, 14, 12, "Goodbye"}}};
    games.Frames(6);
    pick();
    REQUIRE(games.away.events.size() == 2);
    CHECK(games.away.events.back().first == 67);
    CHECK(games.away.events.back().second.words == std::vector<uint32_t>{0x7F8E4});
    REQUIRE(talk.picks.size() == 2);
    CHECK(talk.picks.front().player == ben);
    CHECK(talk.picks.back().info == 14);
    CHECK(mirror.picks.empty());
    talk.reading.active = false;
    games.Frames(6);
    CHECK_FALSE(mirror.screen.open);
}

TEST_CASE("A spoken barter fragment opens on its picker and advances only that character's Speech",
          "[dialogue][barter][rewards][req:party/each-players-own:R8][req:features/dialogue:R3]")
{
    FakeConversation talk, mirror;
    FakeScripts local;
    RewardGames games(&talk, &mirror, &local);
    RewardPlayer observer{cy, third, CharacterId{805}, 303};
    games.Start();
    games.Join(games.away);
    games.Join(observer);
    constexpr uint32_t merchant = 0x13486;
    constexpr ActorLife speaker{SubjectId{merchant}, LifeId{1}};
    games.home.copies.population = std::vector<NpcObservation>{{merchant, 22, Dressed({})}};
    games.Frame(14);
    REQUIRE(games.away.copies.actors.contains(speaker.actor));
    const bool remote = GENERATE(false, true);
    auto& picker = remote ? games.away : games.home;
    const auto actor = remote ? second : first;
    picker.game.Conversations().Vote({DialogueAction::Talk, actor, speaker});
    games.Frame(8);
    picker.game.Conversations().Vote(MakeVote(picker.game.Conversations().Current(), actor, DialogueAction::Pick));
    games.Frame(8);
    REQUIRE(talk.picks.size() == 1);
    const auto line = talk.picks.front();
    CHECK(line.player == picker.seat);
    CHECK(line.character == actor);
    const auto vm = games.host.ScriptInput();
    const ScriptInvocation fragment{vm->View(), {world, line}};
    const auto plan = fragment.Plan({{"Actor", "ShowBarterMenu"}, merchant});
    REQUIRE(plan.open == remote);
    if (plan.open)
        vm->Open(plan.cause, plan.task, merchant);
    else
        CHECK_FALSE(plan.suppress); // The host runs its original native.
    games.Frame(10);
    if (remote)
    {
        REQUIRE(local.menus == std::vector<ScriptMenu>{{ScriptOp::Barter, second, speaker}});
        CHECK(local.targets.front() == games.away.copies.actors.at(speaker.actor).key);
    }
    else
        CHECK(local.menus.empty());

    // FavorDialogueScript.Persuade is personal even though the host runs the fragment.
    const StoryReward practice{.kind = Award::AdvanceSkill, .amount = remote ? 12.f : 10.f, .name = "Speechcraft"};
    const auto award =
        fragment.PlanAward({.self = 0x14, .script = "FavorDialogueScript", .function = "Persuade"}, practice);
    REQUIRE(award.grant.has_value() == remote);
    CHECK(award.runNative == !remote);
    if (award.grant)
        vm->Granted(*award.grant);
    if (award.runNative)
        REQUIRE(games.home.native.Apply(practice, false, std::make_shared<std::atomic_bool>(false)));
    games.Frame(12);
    REQUIRE(picker.native.applied == std::vector{practice});
    REQUIRE(picker.save.sheet);
    CHECK(picker.save.sheet->skills[11].experience == practice.amount);
    CHECK(picker.save.sheet->skills[0].experience == 0);
    CHECK((remote ? games.home : games.away).native.applied.empty());
    CHECK(observer.native.applied.empty());
}

TEST_CASE("Gift tickets can start over after a host load without answering an earlier stack",
          "[dialogue][scripts][gift-menu][load][req:features/dialogue:R5][req:features/session:R3]")
{
    FakeScripts home, away;
    RewardGames games(nullptr, nullptr, &away, &home);
    games.Start();
    games.Join(games.away);
    constexpr uint32_t merchant = 0x13486;
    games.home.copies.population = std::vector<NpcObservation>{{merchant, 22, Dressed({})}};
    games.Frame(14);
    const auto saved = games.host.SavePoint();
    REQUIRE(saved);
    auto& guest = games.away;
    const auto open = [&](WorldId current) {
        const ScriptCause deed{current, {{}, {}, ben, second}};
        REQUIRE(games.host.ScriptInput()->WaitForGift({77, 401, 12}, deed, merchant, {.giving = true}) ==
                ScriptPost::Queued);
        games.Frame(6);
        REQUIRE(guest.holders.gift);
    };
    open(world);
    const auto firstTicket = guest.holders.offers.back().ticket;
    guest.holders.gift = false;
    games.Frame(6);
    REQUIRE(home.numberReturns.size() == 1);
    open(world);
    REQUIRE(guest.holders.offers.back().ticket > firstTicket);
    const auto old = games.host.ScriptInput();
    games.host.AbandonWorld();
    REQUIRE(games.host.ResumeHost(rewindWorld, games.home.profile, &*saved));
    games.Frame(5);
    games.Finish(guest);
    REQUIRE(games.host.ScriptInput() != old);
    REQUIRE(home.numberReturns.size() == 1);
    guest.holders.gift = false; // Skyrim destroyed the old movie during the load.
    games.home.copies.population = std::vector<NpcObservation>{{merchant, 45, Dressed({})}};
    games.Frame(14);
    open(rewindWorld);
    CHECK(guest.holders.offers.back().ticket == firstTicket);
    guest.holders.gift = false;
    games.Frame(6);
    CHECK(home.numberReturns.size() == 2);
    CHECK(away.numberReturns.empty());
}

TEST_CASE("A host reload restarts stat tickets for the guest's next persuasion",
          "[dialogue][scripts][player-stats][load][req:party/each-players-own:R2][req:features/session:R3]")
{
    using namespace std::string_literals;
    FakeConversation talk, mirror;
    FakeScripts home, away;
    RewardGames games(&talk, &mirror, &away, &home);
    games.Start();
    games.Join(games.away);
    auto& guest = games.away.game;
    const auto oldHost = games.host.ScriptInput();
    const auto oldGuest = guest.ScriptInput();
    const ScriptCause deed{world, {{}, {}, ben, second}};
    constexpr WaitingStack stack{77, 401, 12};
    for (const auto* stat : {"Bribes", "Intimidations"})
    {
        REQUIRE(oldHost->WaitForStat(stack, deed, {StatKind::Query, stat}) == ScriptPost::Queued);
        games.Frame(5);
    }
    REQUIRE(home.numberReturns.size() == 2);
    REQUIRE(away.statCalls.size() == 2);
    REQUIRE(away.statCalls.back().ticket == 2);

    SECTION("Skyrim loaded a host save")
    {
        const auto saved = games.host.SavePoint();
        REQUIRE(saved);
        REQUIRE(games.host.ResumeHost(rewindWorld, games.home.profile, &*saved));
        games.Frame(5);
        REQUIRE(games.home.save.key.world == rewindWorld);
        games.Finish(games.away);
    }
    SECTION("Skyrim loaded the earlier image and it was available to send")
    {
        games.home.save.Resume(games.host, rewindWorld, games.home.save.saved);
        games.Frame(24);
    }
    REQUIRE(guest.World() == rewindWorld);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    REQUIRE(guest.ScriptInput() != oldGuest);
    const auto vm = games.host.ScriptInput();
    REQUIRE(vm != oldHost);

    talk.reading.lines = {{ben, {10, 0x36A32, 12, "Persuade"}}};
    games.host.Actors().Report(Dressed(guard));
    games.Frame(8);
    guest.Conversations().Vote({DialogueAction::Talk, second, guard});
    games.Frame(8);
    REQUIRE(mirror.screen.open);
    guest.Conversations().Vote(MakeVote(guest.Conversations().Current(), second, DialogueAction::Pick));
    games.Frame(8);
    REQUIRE(talk.picks.size() == 1);
    const auto line = talk.picks.front();
    REQUIRE(line.player == ben);
    REQUIRE(line.info == 0x36A32);

    vm->Query(5, ScriptCause{rewindWorld, line}, 0, {});
    vm->Start(5, stack.instance);
    const auto plan = vm->Native(stack.instance, 0).Plan({{"Game", "IncrementStat"}});
    REQUIRE(plan.remote);
    REQUIRE_FALSE(plan.suppress);
    away.miscStats = "\x01\0\0\0\x0b\0Persuasions\0\x01\0\0\0"s;
    REQUIRE(vm->WaitForStat(stack, plan.cause, {StatKind::Increment, "Persuasions", 1}) == ScriptPost::Queued);
    games.Frame(5);
    REQUIRE(away.statCalls.size() == 3);
    CHECK(away.statCalls.back().ticket == 1);
    CHECK(away.stats.at("Persuasions") == 1);
    CHECK(home.statCalls.empty());
    REQUIRE(home.numberReturns.size() == 3);
    CHECK(home.numberReturns.back().first == stack);
    CHECK_FALSE(home.numberReturns.back().second);
    const auto recorded = games.host.PlayingCharacter(ben);
    REQUIRE(recorded);
    REQUIRE(recorded->sheet);
    CHECK(recorded->sheet->personal.globals.at(kMiscStats) == away.miscStats);
}

TEST_CASE_METHOD(ConversationGames, "A speaker turns to its guest, follows the next picker and releases its gaze",
                 "[dialogue][ai][headtrack][req:features/dialogue:R7]")
{
    JoinThird();
    constexpr ActorLife npc{SubjectId{0x13486}, LifeId{1}};
    host.Actors().Report(Dressed(first));
    home.copies.population = std::vector{NpcObservation{0x13486, 71, Dressed(npc)}};
    home.menu.head = &home.tracking.sources[npc.actor];
    home.movement.locations[71] = Location{hall};
    Frame(12);
    guest.Ask(npc);
    Frame(12);
    REQUIRE(home.menu.looking == ben);
    CHECK(guest.tracking.shown.at(npc.actor).gaze.target == second);
    CHECK(witness.tracking.shown.at(npc.actor).gaze.target == second);
    REQUIRE(TurnForSpeaker(false, true, home.menu.head->slots[4]->target == second));
    home.movement.locations[71].yaw = 3.1f;
    Frame(12);
    CHECK(guest.movement.positions.at(npc.actor).yaw == Approx(3.1f));
    CHECK(witness.movement.positions.at(npc.actor).yaw == Approx(3.1f));
    home.Ask(npc);
    Frame();
    home.Press(DialogueAction::Pick);
    Frame(12);
    CHECK(guest.tracking.shown.at(npc.actor).gaze.target == first);
    CHECK(witness.tracking.shown.at(npc.actor).gaze.target == first);
    home.Press(DialogueAction::Leave);
    Frame(12);
    CHECK(home.menu.looking == ben);
    CHECK(witness.tracking.shown.at(npc.actor).gaze.target == second);
    guest.Press(DialogueAction::Leave);
    Frame(12);
    CHECK_FALSE(guest.tracking.shown.contains(npc.actor));
    CHECK_FALSE(witness.tracking.shown.contains(npc.actor));
}

TEST_CASE_METHOD(ConversationGames, "Neither player copy offers Talk or Pickpocket and a dead one offers only drag",
                 "[dialogue][copies][crosshair][req:party/between-players:R4]")
{
    host.Actors().Report(Dressed(first));
    Frame(12);
    for (const auto& [side, body] : {std::pair{&home, second}, std::pair{&guest, first}})
    {
        REQUIRE(side->copies.created.at(body.actor) == CopyKind::Player);
        CHECK(DecidePlayerUse(true, false) == PlayerUse::None);
        CHECK(DecidePlayerUse(true, true) == PlayerUse::Drag);
        CHECK(DecideTalk(true, side->id == ana, false, true, true) == TalkPress::Consume);
        side->Ask(body);
    }
    Frame();
    CHECK(home.menu.starts.empty());
    CHECK(DecidePlayerUse(false, false) == PlayerUse::Native);
    guest.Ask();
    Frame();
    REQUIRE(home.menu.starts.size() == 1);
    CHECK(home.menu.starts.front().speaker == guard);
}

TEST_CASE_METHOD(ConversationGames, "A third participant picks the row highlighted by the host after the guest",
                 "[dialogue][req:features/dialogue:R4]")
{
    JoinThird();
    home.menu.reading.lines.push_back({cy, {30, 33, 44, "More"}});
    home.Ask();
    guest.Ask();
    witness.Ask();
    Frame(10);
    guest.menu.screen.highlight = 1;
    Frame();
    CHECK(home.menu.screen.highlight == 1);
    CHECK(witness.menu.screen.highlight == 1);
    home.menu.screen.highlight = 2;
    Frame();
    REQUIRE(witness.menu.screen.highlight == 2);
    CHECK(guest.menu.screen.highlight == 2);
    witness.Press(DialogueAction::Pick, *witness.menu.screen.highlight);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.menu.picks.front().topic == 30);
    CHECK(home.menu.picks.front().player == cy);
}
