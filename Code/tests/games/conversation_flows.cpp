#include <fake/ConversationGames.h>
#include <dialogue/rules/Intercept.h>
#include <game/GameInput.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(ConversationGames, "A guest talks privately and the host joins on the current step",
                 "[dialogue][dialogue-walk][req:features/dialogue:R1][req:features/dialogue:R2]")
{
    guest.Ask();
    guest.Ask();
    Frame();
    REQUIRE(home.menu.starts.size() == 1);
    CHECK(guest.menu.starts.empty());
    CHECK_FALSE(home.menu.screen.open);
    CHECK(guest.menu.screen.open);
    CHECK(home.menu.looking == ben);
    home.Ask({SubjectId{55}, LifeId{2}});
    Frame();
    CHECK_FALSE(home.menu.screen.open);
    CHECK_FALSE(host.Tools().DrainChat().empty());
    guest.Press(DialogueAction::Pick);
    Frame();
    home.Ask();
    Frame();
    CHECK(home.menu.answer == "Work?");
    CHECK(guest.menu.answer == home.menu.answer);
    CHECK(home.menu.starts.size() == 1);
    guest.Press(DialogueAction::Leave);
    Frame();
    CHECK(home.menu.looking == ana);
    CHECK_FALSE(guest.menu.screen.open);
    home.Press(DialogueAction::Leave);
    Frame();
    CHECK(home.menu.ends == 1);
    CHECK_FALSE(home.menu.screen.open);
}

TEST_CASE_METHOD(ConversationGames, "Running the speaker in the background gives the host no pick",
                 "[dialogue][dialogue-walk][req:features/dialogue:R1][req:features/dialogue:R5]")
{
    guest.Ask();
    Frame();
    REQUIRE(home.menu.reading.active);
    REQUIRE_FALSE(home.menu.screen.open);
    REQUIRE_FALSE(guest.menu.drawn.empty());
    const auto turn = guest.Current().turn;

    // Even a press naming the exact displayed row cannot speak for the guest.
    GameInput input;
    input.playing = true;
    input.Vote(MakeVote(guest.Current(), first, DialogueAction::Pick));
    input.Deliver(host, true);
    Frame();
    CHECK(home.menu.picks.empty());
    CHECK(guest.Current().turn == turn);

    guest.menu.Elapse(750);
    REQUIRE(guest.Click());
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.menu.picks.front().character == second);
    CHECK(home.menu.picks.front().info == 13);
    CHECK(guest.menu.picks.empty());
    CHECK_FALSE(home.menu.screen.open);
}

TEST_CASE_METHOD(ConversationGames, "The host can look away until joining and again after leaving a guest's conversation",
                 "[dialogue][dialogue-walk][req:features/dialogue:R1]")
{
    guest.Ask();
    Frame();
    REQUIRE(home.menu.reading.active);
    const auto turn = guest.Current().turn;
    REQUIRE(turn.conversation != ActionId{});
    const auto freeLook = [&] {
        return FreeLookForWitness(true, home.Current().turn.conversation, home.menu.display.turn.conversation);
    };
    CHECK(freeLook());
    home.menu.screen.otherMenu = true;
    Frame();
    CHECK(home.menu.screen.otherMenu);
    CHECK(home.menu.closes == 0);
    CHECK(guest.Current().turn == turn);
    home.menu.screen.otherMenu = false;
    home.Ask();
    Frame();
    CHECK(home.menu.screen.open);
    CHECK_FALSE(freeLook());
    home.Press(DialogueAction::Leave);
    Frame();
    CHECK(freeLook());
    CHECK(guest.Current().turn == turn);
    CHECK(guest.menu.screen.open);
    guest.Press(DialogueAction::Leave);
    Frame();
    CHECK_FALSE(freeLook());
    CHECK(home.menu.ends == 1);
}

TEST_CASE_METHOD(ConversationGames, "Every row is visible and only the eligible picker can run its line",
                 "[dialogue][quests][req:features/dialogue:R3][req:features/dialogue:R4]")
{
    home.Ask();
    Frame();
    REQUIRE(home.menu.drawn.size() == 2);
    CHECK(home.menu.drawn[1].line.text == "Trade [Ria]");
    const auto fills = home.menu.refills;
    home.Press(DialogueAction::Pick, 1);
    Frame();
    CHECK(home.menu.picks.empty());
    CHECK(home.menu.refills == fills + 1);
    guest.Ask();
    Frame();
    CHECK(home.menu.drawn == guest.menu.drawn);
    guest.Press(DialogueAction::Pick);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    const auto& line = home.menu.picks.front();
    CHECK(line.player == ben);
    CHECK(line.conversation == guest.Current().turn.conversation);
    CHECK(line.step == guest.Current().turn.step);
    CHECK(line.step != home.menu.starts.front().step);
    CHECK(line.character == second);
    CHECK(line.speaker == guard);
    CHECK(line.info == 13);
    CHECK(line.quest == 12);
    CHECK(home.menu.looking == ben);
    CHECK(guest.menu.picks.empty());
}

TEST_CASE_METHOD(ConversationGames, "A friend of the party offers every player her line, and a guild line stays personal",
                 "[dialogue][conditions][req:party/who-the-player-is:R4][req:features/dialogue:R4]")
{
    constexpr uint32_t kLydia = 0xA2C8E, kGuild = 0x48362;
    auto& judge = home.menu.conditions;
    judge.speaker = guard;
    judge.local = first;
    judge.party = {{ana, first}, {ben, second}};
    judge.bases = {{guard.actor, kLydia}, {first.actor, FakeConditions::kPlayerBase}, {second.actor, 0xFF000801}};
    judge.ranks[{kLydia, FakeConditions::kPlayerBase}] = 3;
    judge.factions[second.actor] = {kGuild};
    judge.offers = {{{30, 31, 32, "Follow me."}, {{403, false, 0, 1}}}, // Lydia's recruit line (INFO B0EE9).
                    {{33, 34, 32, "About the guild."}, {{71, true, kGuild, 1}}}};
    guest.Ask();
    home.Ask();
    Frame();
    REQUIRE(home.menu.drawn.size() == 2);
    CHECK(home.menu.drawn[0].eligible == std::vector{ana, ben});
    CHECK(home.menu.drawn[1].eligible == std::vector{ben});
    guest.Press(DialogueAction::Pick);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.menu.picks.front().player == ben);
    CHECK(home.menu.picks.front().info == 31);
}

TEST_CASE_METHOD(ConversationGames,
                 "A topic's random lines with one text are one option, said with each picker's own line",
                 "[dialogue][req:features/dialogue:R3][req:features/dialogue:E7]")
{
    // dc4d621a2's case: 25544 rolls a random topic for each player (Lydia's 5C83B or 3015D47 for "Wait here.").
    home.Ask();
    guest.Ask();
    Frame();
    REQUIRE(home.menu.drawn.size() == 2);
    CHECK(home.menu.drawn == guest.menu.drawn);
    CHECK(home.menu.drawn[0].line.text == "Work?");
    CHECK(home.menu.drawn[0].eligible == std::vector{ana, ben});

    SECTION("The host's pick says the host's line")
    {
        home.Press(DialogueAction::Pick);
        Frame();
        REQUIRE(home.menu.picks.size() == 1);
        CHECK(home.menu.picks.front().player == ana);
        CHECK(home.menu.picks.front().info == 11);
    }
    SECTION("The guest's pick says the guest's line")
    {
        guest.Press(DialogueAction::Pick);
        Frame();
        REQUIRE(home.menu.picks.size() == 1);
        CHECK(home.menu.picks.front().player == ben);
        CHECK(home.menu.picks.front().info == 13);
    }
}

TEST_CASE_METHOD(ConversationGames, "Only the first valid pick in the ordered inbox runs",
                 "[dialogue][dialogue-race][req:features/dialogue:R5]")
{
    home.Ask();
    guest.Ask();
    Frame();
    REQUIRE(home.menu.starts.size() == 1);
    const auto stale = MakeVote(guest.Current(), second, DialogueAction::Pick);
    SECTION("A rebuild returns to the same rows before polling")
    {
        const auto fills = guest.menu.refills;
        ++home.menu.reading.build;
        guest.game.Conversations().Vote(stale);
        Frame();
        CHECK(home.menu.picks.empty());
        CHECK(guest.Current().turn.list != stale.turn.list);
        CHECK(guest.menu.refills == fills + 1);
    }
    SECTION("A silent INFO roll keeps the lock but invalidates a click on the old list")
    {
        const auto fills = guest.menu.refills;
        ++home.menu.reading.lines[1].line.info;
        Frame();
        CHECK(guest.menu.refills == fills);
        guest.game.Conversations().Vote(stale);
        Frame();
        CHECK(home.menu.picks.empty());
    }
    SECTION("Both players click, then a double click crosses the next list")
    {
        home.Press(DialogueAction::Pick);
        guest.Press(DialogueAction::Pick, 1);
        guest.Press(DialogueAction::Pick);
        Frame();
        REQUIRE(home.menu.picks.size() == 1);
        CHECK(home.menu.picks.front().player == ana);
        CHECK(guest.menu.answer == "Work?");
        home.menu.reading.lines = {{ben, {10, 22, 12, "Something else"}}};
        Frame();
        guest.game.Conversations().Vote(stale);
        Frame();
        CHECK(home.menu.picks.size() == 1);
        REQUIRE(guest.menu.drawn.size() == 1);
        guest.Press(DialogueAction::Pick);
        Frame();
        CHECK(home.menu.picks.size() == 2);
    }
    SECTION("The same row changes before the request is consumed")
    {
        home.menu.reading.lines.front().line.text = "Pay";
        guest.game.Conversations().Vote(stale);
        Frame();
        CHECK(home.menu.picks.empty());
    }
}

TEST_CASE_METHOD(ConversationGames, "A skip is for exactly the current spoken response",
                 "[dialogue][dialogue-race][voice][req:features/dialogue:R5]")
{
    home.Ask();
    guest.Ask();
    Frame();
    guest.Press(DialogueAction::Skip);
    home.Press(DialogueAction::Skip);
    Frame();
    CHECK(home.menu.skips == 1);
    CHECK(guest.menu.skips == 0);
    REQUIRE(guest.menu.heard.size() == 1);
    CHECK(guest.menu.heard.front().part == SpeechPart::Stop);
}

TEST_CASE_METHOD(ConversationGames, "A witness hears each live line and a late arrival gets only the current step",
                 "[dialogue][join][voice][req:features/dialogue:R6]")
{
    guest.Ask();
    Frame();
    const NpcSpeech file{guard, SpeechPart::Voice, "Data\\Sound\\Voice\\Skyrim.esm\\Guard\\hello.wav"};
    host.Spoken(file);
    host.Spoken({guard, SpeechPart::Subtitle, "Good day."});
    guest.Press(DialogueAction::Pick);
    Frame();
    CHECK(home.menu.heard.empty());
    REQUIRE(guest.menu.heard.size() == 2);
    CHECK(guest.menu.heard.front() == file);
    CHECK(guest.menu.heard.back().force);
    CHECK(host.Tools().DrainChat() == std::vector<ChatLine>{{ben, "Ria", "Work?"}});
    REQUIRE(host.Join(cy, {third}));
    Frame();
    CHECK(witness.menu.heard.empty());
    CHECK(witness.Current() == home.Current());
    CHECK_FALSE(witness.menu.screen.open);
    witness.Ask();
    Frame();
    CHECK(witness.menu.answer == "Work?");
    host.Spoken(file);
    Frame();
    CHECK(witness.menu.heard == std::vector<NpcSpeech>{file});
    CHECK(guest.menu.heard.size() == 3);
}

TEST_CASE_METHOD(ConversationGames, "A lost, dead or fighting speaker releases all menus",
                 "[dialogue][ai][headtrack][req:features/dialogue:R7]")
{
    guest.Ask();
    home.Ask();
    Frame();
    SECTION("Deleted") { host.Actors().RetireNpc(guard); }
    SECTION("Fighting") { home.menu.fighting = true; }
    SECTION("Process gone") { home.menu.lost = true; }
    SECTION("Dead")
    {
        auto dead = Dressed(guard);
        dead.state.dead = true;
        host.Actors().Report(dead);
    }
    Frame();
    CHECK_FALSE(home.menu.screen.open);
    CHECK_FALSE(guest.menu.screen.open);
    CHECK(home.Current() == Conversation{});
}

TEST_CASE("A forced greeting cancels a host gift still waiting for the frame",
          "[dialogue][force-greet][gift-menu][req:features/dialogue:R8]")
{
    ConversationGames games{true};
    auto& home = games.home;
    constexpr HolderMenu merchant{0x13486, 22, true};
    home.copies.population = std::vector<NpcObservation>{{merchant.form, merchant.handle, Dressed({})}};
    home.holders.objects[merchant.form].handle = merchant.handle;
    home.holders.values[plainMug] = 17;
    home.bag.bag[plainMug] = 1;
    home.game.Items().StackChanged(mug);
    games.Frame(12);
    REQUIRE(games.host.HostItems()->CountStack(ana, plainMug) == 1);
    const auto vm = home.game.ScriptInput();
    const ScriptCause line{world, {{}, {}, ana, first}};
    const auto open = [&](WaitingStack aStack) {
        REQUIRE(vm->WaitForGift(aStack, line, merchant.form, {.giving = true}) == ScriptPost::Queued);
        games.Frame(8);
        REQUIRE(home.holders.gift);
        CHECK_FALSE(games.guest.holders.gift);
        REQUIRE(vm->SavePending());
    };
    const auto give = [&] { home.game.Holders().Use({merchant, HolderMove{HolderActions::Give, {plainMug, 1}}}); };
    const auto arrest = [&] { home.Ask({SubjectId{merchant.form}, LifeId{1}}, true); };
    const auto check = [&](WaitingStack aStack, int32_t kept) {
        games.Frame(8);
        CHECK(home.bag.CountStack(plainMug) == kept);
        CHECK(games.host.HostItems()->CountStack(ana, plainMug) == kept);
        CHECK(home.holders.objects.at(merchant.form).items.contains(plainMug) == (kept == 0));
        CHECK_FALSE(vm->SavePending());
        REQUIRE(home.scripts.numberReturns.size() == 1);
        CHECK(home.scripts.numberReturns.front().first == aStack);
        CHECK(home.scripts.numberReturns.front().second == (kept ? 0 : 17));
        home.scripts.numberReturns.clear();
    };

    constexpr WaitingStack stack{77, 401, 12};
    open(stack);
    SECTION("A transfer accepted before the arrest pays its actual value")
    {
        give();
        home.holders.gift = false;
        check(stack, 0);
        arrest();
        games.Frame(8);
        CHECK(home.Current().forced);
        CHECK(home.scripts.numberReturns.empty());
    }
    SECTION("The arrest and the gift reach the host together")
    {
        give();
        arrest();
        check(stack, 1);
        CHECK(home.Current().forced);
        CHECK_FALSE(home.holders.gift);
    }
    SECTION("Retire the last press before Hide without swallowing the next gift")
    {
        home.holders.delayHide = home.menu.screen.otherMenu = home.menu.stuck = true;
        arrest();
        games.Frame(3);
        REQUIRE(home.menu.closes == 1);
        REQUIRE(home.holders.gift);
        give();
        home.holders.gift = home.menu.screen.otherMenu = home.menu.stuck = false;
        check(stack, 1);
        CHECK(home.Current().forced);
        constexpr WaitingStack next{78, 402, 12};
        open(next);
        give();
        home.holders.gift = false;
        check(next, 0);
    }
}

TEST_CASE("An arrest ends the guest's gift and lets the script resume before any late selection",
          "[dialogue][force-greet][gift-menu][req:features/dialogue:R8]")
{
    ConversationGames games{true};
    auto& guest = games.guest;
    constexpr uint32_t merchant = 0x13486;
    games.home.copies.population = std::vector<NpcObservation>{{merchant, 22, Dressed({})}};
    games.Frame(12);
    const ScriptCause give{world, {{}, {}, ben, second}};
    const auto calls = games.host.ScriptInput();
    REQUIRE(calls->WaitForGift({77, 401, 12}, give, merchant, {.giving = true}) == ScriptPost::Queued);
    games.Frame();
    REQUIRE(guest.holders.gift);
    games.home.menu.accepting = GENERATE(true, false);
    games.home.Ask({SubjectId{merchant}, LifeId{1}}, true);
    games.Frame();
    games.home.menu.accepting = true;
    games.Frame(10);
    REQUIRE(guest.Current().forced);
    CHECK_FALSE(guest.holders.gift);
    CHECK_FALSE(calls->SavePending());
    REQUIRE(games.home.scripts.numberReturns.size() == 1);
    CHECK(games.home.scripts.numberReturns.front().second == 0);
}

TEST_CASE("Forced dialogue retires old offers and lets a slow screen miss a choice",
          "[dialogue][force-greet][barter][req:features/dialogue:R8]")
{
    ConversationGames games{true};
    auto& home = games.home;
    auto& guest = games.guest;
    const auto& inventory = *games.host.HostItems();
    constexpr uint32_t merchant = 0x13486;
    home.copies.population = std::vector<NpcObservation>{{merchant, 22, Dressed({})}};
    home.holders.objects[merchant] = {22, {}, {{plainMug, 2}, {goldStack, 100}}};
    guest.holders.objects[merchant].handle = 72;
    games.Frame(12);
    const auto repeat = GENERATE(false, true);
    if (repeat)
    {
        home.Ask({SubjectId{merchant}, LifeId{1}}, true);
        games.Frame();
        REQUIRE(guest.Current().forced);
    }
    const HolderMenu counter{merchant, 72, true};
    guest.game.Holders().Use({counter, {}, false, BarterPrice{}});
    games.Frame();
    const auto buy = [&](int till) {
        guest.game.Holders().Use({counter, HolderMove{HolderActions::Take, {plainMug, 1}}, false,
                                  BarterPrice{{}, 4, till}, 2.f});
    };
    buy(100);
    games.Frame(8);
    REQUIRE(inventory.CountItem(ben, mug) == 1);
    REQUIRE(guest.holders.speech.size() == 1);
    const auto queued = GENERATE(false, true);
    if (queued)
    {
        home.holders.reading = true;
        buy(104);
        games.Frame();
        REQUIRE(inventory.CountItem(ben, mug) == 1);
    }
    guest.menu.stuck = guest.menu.screen.otherMenu = home.menu.screen.otherMenu = true;
    if (repeat)
        home.menu.reading.active = false;
    home.Ask({SubjectId{merchant}, LifeId{1}}, true);
    if (!queued)
    {
        buy(104);
        guest.game.BetweenFrames(); // The packet was sent before the guest saw the interrupt.
    }
    home.holders.reading = false;
    games.Frame(8);
    CHECK(inventory.CountItem(ben, mug) == 1);
    CHECK(inventory.CountItem(ben, kGold) == 6);
    CHECK(home.holders.objects.at(merchant).items.at(goldStack) == 104);
    CHECK(guest.holders.speech.size() == 1);
    buy(104); // A slow movie is still visible on the guest.
    games.Frame();
    CHECK(inventory.CountItem(ben, mug) == 1);
    CHECK(home.menu.looking == ben);
    CHECK(home.menu.closes == 1);
    CHECK(guest.menu.closes == 1);
    CHECK(guest.menu.drawn.empty());
    REQUIRE_FALSE(home.menu.drawn.empty());
    home.Press(DialogueAction::Pick);
    games.Frame();
    CHECK(home.menu.looking == ana);
    guest.menu.screen.otherMenu = false;
    games.Frame();
    CHECK(guest.menu.answer == "Work?");
    CHECK(guest.menu.drawn.empty());

    home.menu.screen.otherMenu = true;
    home.menu.reading.lines = {{ana, {22, 23, 24, "Next"}}};
    games.Frame();
    CHECK_FALSE(home.menu.screen.open);
    CHECK(home.menu.closes == 1);
    CHECK_FALSE(guest.menu.drawn.empty());
    home.menu.screen.otherMenu = false;
    games.Frame();
    CHECK(home.menu.drawn == guest.menu.drawn);
}

TEST_CASE("A menu opening in flight during a forced greeting leaves no live viewer",
          "[dialogue][force-greet][barter][container-transfer][req:features/dialogue:R8]")
{
    ConversationGames games{true};
    auto& home = games.home;
    auto& guest = games.guest;
    constexpr uint32_t merchant = 0x13486;
    home.copies.population = std::vector<NpcObservation>{{merchant, 22, Dressed({})}};
    home.holders.objects[merchant] = {22, {}, {{plainMug, 1}, {goldStack, 20}}};
    guest.holders.objects[merchant].handle = 72;
    games.Frame(8);

    home.Ask({SubjectId{merchant}, LifeId{1}}, true);
    HolderInput open{{merchant, 72, true}};
    if (GENERATE(false, true))
        open.barter.emplace();
    guest.game.Holders().Use(open);
    guest.game.BetweenFrames(); // The opening crossed the forced greeting on the wire.
    games.Frame(8);
    REQUIRE(guest.Current().forced);
    const auto reads = home.holders.reads;
    // An actor copy can receive the initial contents even as a bystander.
    const auto before = guest.holders.objects.at(merchant).items;
    home.holders.objects.at(merchant).items[goldStack] += 10;
    home.game.Holders().Changed(merchant);
    games.Frame();
    CHECK(home.holders.reads == reads);
    CHECK(guest.holders.objects.at(merchant).items == before);
}

TEST_CASE_METHOD(ConversationGames, "A guard can greet again on the frame the old conversation ends",
                 "[dialogue][force-greet][req:features/dialogue:R8]")
{
    home.Ask(guard, true);
    Frame();
    const auto previous = guest.Current().turn.conversation;
    REQUIRE(previous != ActionId{});
    home.Ask(guard, true);
    Frame();
    CHECK(home.menu.starts.size() == 1);
    CHECK(guest.Current().turn.conversation == previous);

    home.menu.reading.active = false;
    home.Ask(guard, true);
    Frame();
    CHECK(home.menu.starts.size() == 2);
    CHECK(guest.Current().turn.conversation != previous);
    CHECK(guest.Current().forced);
}

TEST_CASE_METHOD(ConversationGames, "A blocking guard greeting offers its reply only when Skyrim shows the list",
                 "[dialogue][force-greet][req:features/dialogue:R5][req:features/dialogue:R8]")
{
    auto& reading = home.menu.reading;
    reading.choices = true;
    reading.lines = {{ben, {0x2A37F, 0x34037, 0x267EB, "You're making a mistake..."}}};
    home.Ask(guard, true);
    Frame();
    REQUIRE(guest.menu.screen.open);
    guest.menu.Elapse(750);
    CHECK(guest.menu.drawn.empty());
    CHECK(home.menu.drawn.empty());
    CHECK_FALSE(guest.Click());

    // 35285 rebuilds the same choices immediately before the native 52857.
    ++reading.build;
    reading.shown = true;
    Frame();
    REQUIRE(home.menu.picks.empty());
    REQUIRE(guest.menu.drawn.size() == 1);
    guest.menu.Elapse(750);
    REQUIRE(guest.Click());
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.menu.picks.front().player == ben);
    CHECK(home.menu.picks.front().topic == 0x2A37F);
    CHECK(home.menu.picks.front().info == 0x34037);
}

TEST_CASE_METHOD(ConversationGames, "Invisible Continue shows no choices and a goodbye cannot reopen the menu",
                 "[dialogue][force-greet][req:features/dialogue:R5]")
{
    home.menu.reading.continued = true;
    home.Ask(guard, true);
    Frame();
    CHECK(guest.menu.screen.open);
    CHECK(guest.menu.drawn.empty());
    home.menu.reading.shown = true;
    Frame();
    CHECK_FALSE(guest.menu.drawn.empty());
    CHECK(home.menu.drawn == guest.menu.drawn);
    home.menu.reading.goodbye = true;
    guest.Press(DialogueAction::Leave);
    Frame();
    guest.Ask();
    Frame();
    CHECK_FALSE(guest.menu.screen.open);
    CHECK(home.menu.ends == 0);
}

TEST_CASE_METHOD(ConversationGames, "A guest can skip consecutive hidden responses without a list refill",
                 "[dialogue][voice][force-greet][req:features/dialogue:R5]")
{
    home.menu.reading.continued = true;
    home.Ask(guard, true);
    Frame();
    REQUIRE(guest.menu.ready == 1);
    const auto previous = MakeVote(guest.Current(), second, DialogueAction::Skip);
    guest.Press(DialogueAction::Skip);
    Frame();
    CHECK(home.menu.skips == 1);
    CHECK(guest.menu.ready == 2);
    guest.game.Conversations().Vote(previous);
    Frame();
    CHECK(home.menu.skips == 1);
    CHECK(guest.menu.ready == 3);
    guest.Press(DialogueAction::Skip);
    Frame();
    CHECK(home.menu.skips == 2);
    CHECK(guest.menu.ready == 4);
    CHECK(guest.menu.refills == 0);
    CHECK(guest.menu.drawn.empty());
}

TEST_CASE_METHOD(ConversationGames, "Travel, departure and stale callbacks cannot submit actions",
                 "[dialogue][dialogue-race][req:features/dialogue:R1]")
{
    GameInput input;
    const DialogueVote talk{DialogueAction::Talk, second, guard};
    input.Vote(talk);
    input.playing = true;
    input.Deliver(guest.game, true);
    Frame();
    CHECK(home.menu.starts.empty());
    input.Vote(talk);
    input.replaced = true;
    input.Deliver(guest.game, true);
    Frame();
    CHECK(home.menu.starts.empty());
    guest.Ask();
    Frame();
    host.Leave(ben);
    Frame();
    CHECK(home.menu.ends == 1);
}

TEST_CASE_METHOD(ConversationGames, "A delayed forced screen never resurrects a finished conversation",
                 "[dialogue][force-greet][req:features/dialogue:R8]")
{
    guest.menu.stuck = guest.menu.screen.otherMenu = true;
    home.Ask(guard, true);
    Frame(190);
    CHECK(guest.menu.closes > 1);
    CHECK_FALSE(guest.menu.screen.open);
    CHECK_FALSE(guest.game.Tools().DrainChat().empty());
    home.menu.lost = true;
    Frame();
    guest.menu.screen.otherMenu = false;
    Frame();
    CHECK_FALSE(guest.menu.screen.open);
    CHECK(guest.Current() == Conversation{});
}

TEST_CASE_METHOD(ConversationGames, "Host input and a guest rejoin agree while an answer is in progress",
                 "[dialogue][dialogue-walk][req:features/dialogue:R1]")
{
    home.Ask();
    guest.Ask();
    Frame();
    guest.Press(DialogueAction::Pick);
    Frame();
    guest.Press(DialogueAction::Leave);
    Frame();
    CHECK_FALSE(guest.menu.screen.open);
    guest.Ask();
    Frame();
    CHECK(guest.menu.answer == "Work?");
    CHECK(guest.menu.skips == 0);
    CHECK(home.menu.starts.size() == 1);
    CHECK(home.menu.picks.size() == 1);
    CHECK(home.menu.looking == ana);
}

TEST_CASE_METHOD(ConversationGames, "A hover is local and a later keyboard move is shared",
                 "[dialogue][dialogue-race][req:features/dialogue:R4]")
{
    home.Ask();
    guest.Ask();
    Frame(9);
    guest.menu.screen.cursor = std::pair{12.f, 3.f};
    guest.menu.screen.highlight = 1;
    Frame();
    CHECK(home.menu.screen.highlight == 0);
    CHECK(guest.menu.screen.highlight == 1);
    guest.menu.screen.highlight = 0;
    Frame();
    guest.menu.screen.highlight = 1;
    Frame();
    CHECK(home.menu.screen.highlight == 1);
    CHECK(home.Current().highlight == 1);
    home.menu.reading.lines.pop_back();
    Frame();
    CHECK(guest.menu.screen.highlight == 0);
}

TEST_CASE_METHOD(ConversationGames, "A greeting without a manager speaker has a visible refusal",
                 "[dialogue][req:features/dialogue:R1]")
{
    home.menu.nothing = true;
    guest.Ask();
    Frame();
    CHECK_FALSE(guest.menu.screen.open);
    const auto chat = guest.game.Tools().DrainChat();
    REQUIRE(chat.size() == 1);
    CHECK(chat.front().text == "They have nothing to say.");
    home.menu.nothing = false;
    home.Ask();
    Frame();
    CHECK(home.menu.screen.open);
}

TEST_CASE_METHOD(ConversationGames, "A forced conversation replaces a private one and rejects its old choice",
                 "[dialogue][force-greet][dialogue-race][req:features/dialogue:R8]")
{
    constexpr ActorLife courier{SubjectId{701}, LifeId{8}};
    host.Actors().Report(Dressed(courier));
    guest.Ask();
    Frame();
    const auto old = MakeVote(guest.Current(), second, DialogueAction::Pick);
    guest.Ask(courier, true);
    Frame();
    CHECK(home.Current().speaker == guard);
    home.Ask(courier, true);
    guest.game.Conversations().Vote(old);
    Frame();
    CHECK(home.menu.picks.empty());
    CHECK(home.menu.ends == 1);
    CHECK(home.Current().speaker == courier);
    CHECK(guest.menu.display.speaker == courier);
    CHECK(guest.menu.screen.open);
    CHECK(home.menu.screen.open);
    CHECK(home.Current().forced);
}

TEST_CASE_METHOD(ConversationGames, "Dead players cannot draw a forced greeting or keep the speaker",
                 "[dialogue][force-greet][ai][headtrack][req:features/dialogue:R7][req:features/dialogue:R8]")
{
    host.SetPlayer(ana, {first, false});
    home.Ask(guard, true);
    Frame();
    CHECK(home.menu.looking == ben);
    CHECK_FALSE(home.menu.screen.open);
    CHECK(guest.menu.screen.open);
    host.SetPlayer(ben, {second, false});
    Frame();
    CHECK(guest.Current() == Conversation{});
    CHECK_FALSE(guest.menu.screen.open);
}

TEST_CASE_METHOD(ConversationGames, "Two highlights in one delivery can return to the original row",
                 "[dialogue][dialogue-race][req:features/dialogue:R4]")
{
    guest.Ask();
    home.Ask();
    Frame(8);
    guest.menu.screen.highlight = 1;
    Frame(1);
    // The first vote is already in the host's inbox when its player restores the first row.
    for (auto& packet : guest.game.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    home.Press(DialogueAction::Highlight, 0);
    Frame();
    CHECK(home.Current().highlight == 0);
    CHECK(guest.menu.screen.highlight == 0);
    CHECK(home.menu.screen.highlight == 0);
}

TEST_CASE_METHOD(ConversationGames, "A blocked game resumes the active forced step without replaying missed audio",
                 "[dialogue][voice][join][force-greet][req:features/dialogue:R8][req:general/arriving-later:R2]")
{
    home.Ask(guard, true);
    Frame();
    REQUIRE(home.Current().forced);
    REQUIRE(home.menu.starts.size() == 1);
    CHECK(home.menu.starts.front().player == ben);
    REQUIRE_FALSE(home.menu.drawn.empty());
    CHECK(guest.menu.drawn == home.menu.drawn);
    guest.menu.accepting = false;
    host.Spoken({guard, SpeechPart::Voice, "Data\\Sound\\Voice\\Skyrim.esm\\Guard\\line.wav"});
    home.Press(DialogueAction::Pick);
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.menu.picks.front().player == ana);
    const auto turn = home.Current().turn;
    REQUIRE(host.Join(cy, {third}));
    guest.menu.accepting = true;
    Frame();
    CHECK(guest.menu.heard.empty());
    CHECK(witness.menu.heard.empty());
    CHECK(guest.menu.answer == "Work?");
    CHECK(witness.menu.answer == "Work?");
    CHECK(home.Current().turn == turn);
    CHECK(guest.Current() == home.Current());
    CHECK(witness.Current() == home.Current());
    CHECK(home.menu.starts.size() == 1);
    home.menu.reading.active = false;
    Frame();
    for (const auto* side : {&home, &guest, &witness})
        CHECK_FALSE(side->menu.screen.open);
}

TEST_CASE_METHOD(ConversationGames, "A leave and rejoin in one delivery do not latch the menu closed",
                 "[dialogue][dialogue-race][dialogue-walk][req:features/dialogue:R1]")
{
    home.Ask();
    guest.Ask();
    Frame();
    const auto turn = guest.Current().turn;
    guest.Press(DialogueAction::Leave);
    guest.Ask();
    Frame();
    CHECK(guest.Current().turn == turn);
    CHECK(guest.menu.screen.open);
    CHECK(guest.menu.display.turn == turn);
    CHECK(home.menu.starts.size() == 1);
}

TEST_CASE_METHOD(ConversationGames, "A forced greeting replaces a leftover native dialogue movie",
                 "[dialogue][force-greet][req:features/dialogue:R8]")
{
    guest.menu.screen.open = guest.menu.screen.ready = true;
    guest.menu.answer = "An old speaker";
    home.Ask(guard, true);
    Frame(8);
    CHECK(guest.menu.screen.open);
    CHECK(guest.menu.answer.empty());
    CHECK(guest.menu.drawn == home.menu.drawn);
    CHECK(guest.menu.display.turn == home.Current().turn);
}

TEST_CASE_METHOD(ConversationGames, "An unloaded speaker stays silent without losing its subtitle or the next voice",
                 "[copies][dialogue][voice][req:features/dialogue:R6]")
{
    constexpr ActorLife vilkas{SubjectId{0x1a695}, LifeId{1}};
    host.Actors().Report(Dressed(vilkas));
    Frame(12);
    auto& speaker = guest.copies.actors.at(vilkas.actor);
    const auto registered = speaker.key;
    SECTION("The model is still loading")
    {
        speaker.key.model = 0;
    }
    SECTION("The process has gone")
    {
        speaker.process = false;
    }
    const NpcSpeech line{vilkas, SpeechPart::Voice, "Data\\Sound\\Voice\\Skyrim.esm\\Vilkas\\hello.wav"};
    const NpcSpeech words{vilkas, SpeechPart::Subtitle, "Hello."};
    const NpcSpeech reply{guard, SpeechPart::Voice, "Data\\Sound\\Voice\\Skyrim.esm\\Guard\\hello.wav"};
    host.Spoken(line);
    host.Spoken(words);
    host.Spoken(reply);
    Frame();
    CHECK(guest.menu.heard == std::vector<NpcSpeech>{words, reply});
    speaker.process = true;
    guest.copies.Rebuild(vilkas.actor);
    guest.game.Actors().Changed({registered, speaker.key});
    Frame();
    CHECK(guest.menu.heard.size() == 2);
    host.Spoken(line);
    Frame();
    CHECK(guest.menu.heard == std::vector<NpcSpeech>{words, reply, line});
}
