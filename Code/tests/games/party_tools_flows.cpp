#include <fake/PairGames.h>
#include <fake/SaveGames.h>
#include <join/SavePublication.h>
#include <tools/rules/Difficulty.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(Party, "The same lines reach everyone under the names in use when they spoke",
                 "[party][chat][req:features/tools:R1][req:features/tools:R3][req:general/same-on-every-game:R4]")
{
    REQUIRE(host.Tools().DrainChat().size() == 1);
    REQUIRE(guest.Tools().DrainChat().empty());
    auto caller = Dressed(second);
    guest.Actors().Report(caller);
    CHECK(guest.Tools().Submit("  <b>hello</b>  ").action == ChatAction::Ignore);
    caller.looks.name = "Runa";
    caller.state.level = 28;
    caller.state.health = {150, 50, 50};
    guest.Actors().Report(caller);
    CHECK(guest.Tools().Submit("OnlineHost: leaving\nnow").action == ChatAction::Ignore);
    Settle();

    const auto lines = host.Tools().DrainChat();
    REQUIRE(lines.size() == 2);
    CHECK(lines.front() == ChatLine{ben, "Ria", "  <b>hello</b>  "});
    CHECK(lines.back() == ChatLine{ben, "Runa", "OnlineHost: leavingnow"});
    CHECK(guest.Tools().DrainChat() == lines);
    CHECK(guest.Tools().DrainChat().empty());
    CHECK(host.Tools().Roster() == std::vector<PartyRow>{{ben, "Runa", false, 28, .25f}});
    const auto others = guest.Tools().Roster();
    REQUIRE(others.size() == 1);
    CHECK(others.front().player == ana);
    CHECK(others.front().host);
    CHECK(others.front().health == -1.f);

    auto leader = Dressed(first);
    leader.looks.name = "Ana";
    leader.state.health.current = 100;
    host.Actors().Report(leader);
    Settle();
    CHECK(guest.Tools().Roster() == std::vector<PartyRow>{{ana, "Ana", true, 27, .5f}});
}

TEST_CASE_METHOD(Party, "Steam intents, syntax errors and local refusals stay on the typing game",
                 "[chat][steam][settings][req:features/tools:R2][req:features/tools:R4]")
{
    REQUIRE(host.Tools().DrainChat().size() == 1);
    auto& tools = guest.Tools();
    const auto invite = tools.Submit("/invite Ana Maria");
    CHECK(invite.action == ChatAction::Invite);
    CHECK(invite.text == "Ana Maria");
    CHECK(tools.Submit("/steam").action == ChatAction::Steam);
    CHECK(tools.Submit("/leave").action == ChatAction::Leave);
    CHECK(tools.Submit("/invite").action == ChatAction::Ignore);
    CHECK(tools.Submit("/difficulty novice").action == ChatAction::Ignore);
    SavePublication access;
    access.Begin(SaveMode::Guest, 1);
    tools.Refuse(access.Refusal(SaveRequest::Load, SaveFailure::GuestLoad).notice);
    tools.Refuse(access.Refusal(SaveRequest::Save, SaveFailure::GuestSave).notice);
    CHECK(guest.Outgoing().empty());
    Settle();
    CHECK(host.Tools().DrainChat().empty());
    const auto lines = tools.DrainChat();
    REQUIRE(lines.size() == 4);
    CHECK(lines.front().text.starts_with("Use /invite"));
    CHECK(lines.at(1).text == kHostDifficultyOnly);
    CHECK(lines.at(2).text.starts_with("Only the host loads saves"));
    CHECK(lines.back().text.starts_with("Only the host saves"));
    for (const auto& line : lines)
    {
        CHECK(line.system);
        CHECK_FALSE(line.perished);
    }
}

TEST_CASE_METHOD(Party, "A death is red once per life and leaving removes exactly that player",
                 "[death][session][chat][req:features/tools:R2]")
{
    REQUIRE(host.Tools().DrainChat().size() == 1);
    guest.Actors().Report(Dressed(second));
    Settle();
    host.SetPlayer(ben, {second, false});
    host.SetPlayer(ben, {second, false});
    Settle();
    const auto lines = guest.Tools().DrainChat();
    REQUIRE(lines.size() == 1);
    CHECK(lines.front() == ChatLine{{}, {}, "Ria has perished.", true, true});
    CHECK(host.Tools().DrainChat() == lines);
    REQUIRE(host.Tools().Roster().size() == 1);
    CHECK(host.Tools().Roster().front().health == 0.f);

    const ActorLife next{second.actor, LifeId{77}};
    host.SetPlayer(ben, {next});
    guest.Actors().Report(Dressed(second));
    Settle();
    CHECK(host.Tools().Roster().front().health == -1.f);
    host.SetPlayer(ben, {next, false});
    Settle();
    CHECK(guest.Tools().DrainChat() == lines);
    CHECK(host.Tools().DrainChat() == lines);
    host.Leave(ben);
    host.Leave(ben);
    Settle();
    CHECK(host.Tools().Roster().empty());
    CHECK(host.Tools().DrainChat() == std::vector<ChatLine>{{{}, {}, "Ria left the party.", true}});
}

TEST_CASE_METHOD(SaveGames, "The latest sheet names the player on arrival, in chat and on death",
                 "[session][chat][death][req:features/tools:R2][req:features/tools:R3]")
{
    CharacterSheet sheet{"Ben", 13, "player base"};
    for (uint8_t id = 6; id <= 23; ++id)
        sheet.values[id] = 50;
    sheet.permanent = {{24, 100}, {25, 110}, {26, 120}, {32, 300}};
    sheet.values.insert(sheet.permanent.begin(), sheet.permanent.end());
    sheet.values[133] = 2;
    brought.account = 202;
    brought.sheet = sheet;
    Arrive();
    CHECK(host.Tools().DrainChat() == std::vector<ChatLine>{{{}, {}, "Ben joined the party.", true}});
    CHECK(guest.Tools().DrainChat().empty());
    CHECK(host.Tools().Roster() == std::vector<PartyRow>{{ben, "Ben", false, 13, -1.f}});

    guest.Actors().Report(Dressed(second));
    sheet.name = "Vilkas";
    sheet.level = 28;
    guest.ReportCharacter(guestId, second, sheet);
    CHECK(guest.Tools().Submit("here").action == ChatAction::Ignore);
    Frame(4);
    const std::vector<PartyRow> renamed{{ben, "Vilkas", false, 28, .9f}};
    REQUIRE(host.Tools().Roster() == renamed);
    // Confirming the same life cannot republish Ria's older appearance over the sheet.
    host.SetPlayer(ben, {second, true});
    Frame(4);
    CHECK(host.Tools().Roster() == renamed);
    CHECK(guest.Tools().Name(ben) == "Vilkas");
    host.SetPlayer(ben, {second, false});
    Frame(4);
    const auto lines = host.Tools().DrainChat();
    REQUIRE(lines.size() == 2);
    CHECK(lines.front() == ChatLine{ben, "Vilkas", "here"});
    CHECK(lines.back() == ChatLine{{}, {}, "Vilkas has perished.", true, true});
    CHECK(guest.Tools().DrainChat() == lines);
    CHECK(host.Tools().Roster() == std::vector<PartyRow>{{ben, "Vilkas", false, 28, 0.f}});
}

TEST_CASE_METHOD(PairGames, "The victim, attacker and witness read the credited death once",
                 "[death][chat][friendly-fire][req:features/tools:R2]")
{
    auto attacker = Dressed(second);
    attacker.looks.name = "Ben";
    guest.game.Actors().Report(attacker);
    Frame(4);
    for (auto* game : {&host, &guest.game, &observer.game})
        static_cast<void>(game->Tools().DrainChat());
    const auto active = Begin(guest, Swing(second, third));
    guest.Execute(guest.Queue(active));
    guest.Input()->Ended(active);
    Frame(8);
    REQUIRE(Dead(third));
    for (auto* game : {&host, &guest.game, &observer.game})
    {
        const auto lines = game->Tools().DrainChat();
        REQUIRE(lines.size() == 1);
        CHECK(lines.front() == ChatLine{{}, {}, "Ria was killed by Ben.", true, true});
    }
}

TEST_CASE_METHOD(SaveGames, "An installed guest gets the current party and difficulty without earlier events",
                 "[chat][session][settings][req:features/tools:R4]"
                 "[req:general/arriving-later:R1][req:general/arriving-later:R3]")
{
    host.Tools().ChooseDifficulty(4);
    host.Actors().Report(Dressed(first));
    Frame(4);
    const auto earlier = SaveNow();
    REQUIRE(host.Enter(ben, brought));
    Frame(4);
    PickUp();
    Frame();
    REQUIRE(guest.Entry().phase == EntryPhase::Transfer);
    CHECK(host.Tools().Submit("before arrival").action == ChatAction::Ignore);
    CHECK(host.Tools().Submit("/difficulty Legendary").action == ChatAction::Ignore);
    auto current = Dressed(first);
    current.looks.name = "Ana";
    current.state.health.current = 50;
    host.Actors().Report(current);
    Frame(18);

    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(guest.Tools().DrainChat().empty());
    const auto lines = host.Tools().DrainChat();
    REQUIRE(lines.size() == 2);
    CHECK(lines.front().text == "before arrival");
    CHECK(lines.back() == ChatLine{{}, {}, host.Tools().Name(ben) + " joined the party.", true});
    CHECK(guest.Tools().Roster() == std::vector<PartyRow>{{ana, "Ana", true, 27, .25f}});
    CHECK(guest.Tools().Difficulty() == 5);
    guest.Tools().ChooseDifficulty(0);
    Frame(3);
    CHECK(guest.Tools().Difficulty() == 5);

    CHECK(guest.Tools().Submit("old world").action == ChatAction::Ignore);
    Frame(4); // Leave these lines undrained at both ends.
    Resume(rewindWorld, earlier);
    Frame(24);
    REQUIRE(guest.World() == rewindWorld);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(host.Tools().DrainChat().empty());
    CHECK(guest.Tools().DrainChat().empty());
    CHECK(host.Tools().Difficulty() == 5);
    CHECK(guest.Tools().Difficulty() == 5);
    REQUIRE(guest.Tools().Roster().size() == 1);
    CHECK(guest.Tools().Roster().front().name == "Ria");
    host.Tools().ChooseDifficulty(0);
    Frame(4);
    CHECK(guest.Tools().Difficulty() == 0);
}

TEST_CASE("Each purse pays its own expenses and only story income and charges are shared",
          "[purse][req:party/the-partys:R5][req:party/party-payment:R4]")
{
    Party p;
    const auto check = [&](int host, int guest) {
        p.Settle();
        CHECK(p.authority.CountItem(ana, kGold) == host);
        CHECK(p.authority.CountItem(ben, kGold) == guest);
        CHECK(p.home.bag[goldStack] == host);
        CHECK(p.away.bag[goldStack] == guest);
    };
    p.away.bag[goldStack] = 100;
    p.guest.Items().StackChanged(kGold);
    check(0, 100);
    p.home.bag[goldStack] = 100;
    p.host.Items().StackChanged(kGold);
    check(100, 100);
    p.home.bag[goldStack] -= 40;
    p.host.Items().StackChanged(kGold);
    p.away.bag[goldStack] -= 30;
    p.guest.Items().StackChanged(kGold);
    check(60, 70);
    REQUIRE(p.host.Grant({kGold, 25}));
    check(85, 95);
    p.authority.Charge(ben, kGold, 10, {Operation::WorldScript});
    check(80, 90);
    p.authority.Charge(ben, kGold, 1000, {Operation::Personal});
    check(80, 0);
}

TEST_CASE_METHOD(Party, "Every screen names the spender once and ordinary income stays quiet",
                 "[purse][chat][req:features/tools:R2]")
{
    auto player = Dressed(first);
    player.looks.name = "Vera";
    host.Actors().Report(player);
    guest.Actors().Report(Dressed(second));
    Settle();
    static_cast<void>(host.Tools().DrainChat());
    static_cast<void>(guest.Tools().DrainChat());
    const bool local = GENERATE(true, false);
    auto& native = local ? home : away;
    auto& game = local ? host : guest;
    native.bag[goldStack] = 100;
    game.Items().StackChanged(kGold);
    Settle();
    CHECK(host.Tools().DrainChat().empty());
    CHECK(guest.Tools().DrainChat().empty());
    native.bag[goldStack] -= 30;
    game.Items().StackChanged(kGold);
    game.Items().StackChanged(kGold);
    Settle();
    CHECK(authority.CountItem(local ? ana : ben, kGold) == 70);
    CHECK(authority.CountItem(local ? ben : ana, kGold) == 0);
    const std::vector<ChatLine> expected{{{}, {}, local ? "Vera spent 30 gold" : "Ria spent 30 gold", true}};
    CHECK(host.Tools().DrainChat() == expected);
    CHECK(guest.Tools().DrainChat() == expected);
}
