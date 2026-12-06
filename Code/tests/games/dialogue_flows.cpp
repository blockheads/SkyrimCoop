// Dialogue across games (DialogueService with HostConversation and GuestDialogue; the host's rules, HostDialogue): a
// guest talking to its copy of a host NPC starts the host's game's conversation with the NPC, its menu shows the
// host's game's list, its pick is said by the host's game, and the conversation ends for everyone.
#include "FakeDialogue.h"
#include <cmath>
#include <dialogue/DialogueService.h>
#include <core/MenuEvent.h>
#include "Party.h"
#include "Fixtures.h"
#include <core/SessionNoticeEvent.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/SharedDialogue.h>
#include <core/SessionIds.h>

namespace
{
constexpr uint32_t kSmoke = 0x00031D2E;
constexpr uint32_t kGuard = 0x0001A67C;
constexpr uint32_t kFoe = 0x000A2C8E; // Lydia
const IDialogueBridge::Option kNews{.Topic = 0x1001, .Info = 0x2001, .Text = "What's the news?"};
const IDialogueBridge::Option kGoodbye{.Topic = 0x1002, .Info = 0x2002, .Text = "Goodbye."};
const IDialogueBridge::Option kMore{.Topic = 0x1003, .Info = 0x2003, .Text = "Tell me more."};

// The chat's system lines this game's player reads (SessionNoticeEvent).
struct Notices
{
    explicit Notices(World& aGame) { aGame.GetDispatcher().sink<SessionNoticeEvent>().connect<&Notices::On>(*this); }
    void On(const SessionNoticeEvent& acNotice) { Lines.push_back(acNotice.Text); }
    std::vector<std::string> Lines;
};

// The chat lines the host's rules send this game (NotifyChatMessageBroadcast).
struct ChatLines
{
    explicit ChatLines(World& aGame) { aGame.GetDispatcher().sink<NotifyChatMessageBroadcast>().connect<&ChatLines::On>(*this); }
    void On(const NotifyChatMessageBroadcast& acLine) { Lines.push_back(acLine.ChatMessage); }
    [[nodiscard]] bool Has(const std::string& acLine) const { return std::ranges::find(Lines, acLine) != Lines.end(); }
    std::vector<std::string> Lines;
};

// The conversations the host's rules start on the host's game for a guest's ask (NotifyDialogueStart), by NPC.
struct Starts
{
    explicit Starts(World& aGame) { aGame.GetDispatcher().sink<NotifyDialogueStart>().connect<&Starts::On>(*this); }
    void On(const NotifyDialogueStart& acStart) { Npcs.push_back(acStart.NpcId); }
    std::vector<uint32_t> Npcs;
};

FakeDialogue& Dialogue(World& aGame)
{
    return aGame.ctx().at<FakeDialogue&>();
}

// The game's data, the same in every game: the guard's topics, and what the news leads to.
void Topics(World& aGame)
{
    auto& dialogue = Dialogue(aGame);
    dialogue.Greeting = {kNews, kGoodbye};
    dialogue.After = {{kNews.Topic, {kMore, kGoodbye}}, {kMore.Topic, {kGoodbye}}, {kGoodbye.Topic, {}}};
}
} // namespace

SCENARIO("A guest talks to a host NPC: the host's game runs the conversation, the guest picks its lines", "[dialogue]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());

    uint32_t guard = 0;
    party.As(party.Host(), [&] { guard = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the guard");
    party.Agree("the games agree on the guard");
    const uint32_t cCopy = guest.CopiesOf(kGuard)[0];

    // Script this fixture's graph as Skyrim's observed talking idle: the query does not perform,
    // the selected line gestures, and the goodbye stops it. Real services carry the actions.
    for (auto* engine : {&host, &guest})
        engine->GraphTransitions = {{{"MotionDrivenDialogue", "MotionDrivenDialogueGeneric"}, "DialogueGeneric"},
                                    {{"DialogueGeneric", "IdleStopInstant"}, "MotionDrivenDialogue"}};
    host.Actors.at(guard).GraphState = guest.Actors.at(cCopy).GraphState = "MotionDrivenDialogue";
    hostTalk.OnSaid = [&](const IDialogueBridge::Option& option) {
        ActionEvent gesture;
        if (option.Topic == kNews.Topic)
        {
            gesture.ActionId = 0x489F1;
            gesture.EventName = "MotionDrivenDialogueGeneric";
            gesture.IdleId = 0x10DEB6;
            REQUIRE(host.PerformAnimation(guard, gesture, true));
            gesture.IdleId = 0x10DEB8;
        }
        else
        {
            gesture.ActionId = 0x7F8E3;
            gesture.EventName = "IdleStopInstant";
            gesture.IdleId = 0x7F8E4;
        }
        REQUIRE(host.PerformAnimation(guard, gesture));
    };

    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(cCopy); });
    party.Until([&] { return guestTalk.MenuOpen && guestTalk.Speaker == cCopy && hostTalk.Speaker == guard; },
                "the guest's menu opens on its copy, the host's game talks to the guard");
    THEN("the host's player plays on: its game's conversation runs without its menu") CHECK(!hostTalk.MenuOpen);
    party.Until([&] { return guestTalk.Options == std::vector{kNews, kGoodbye}; },
                "the guest's menu shows the guard's topics");

    party.As(party.Guest(), [&] { guestTalk.PlayerPicks(0); });
    party.Until([&] { return guestTalk.Options == std::vector{kMore, kGoodbye}; },
                "the host's game says the guest's pick, and the guest's menu shows what it leads to");
    CHECK(hostTalk.Said == std::vector{kNews});
    CHECK(guestTalk.Said.empty());
    party.Agree("the talking NPC's gestures match during the conversation");
    CHECK(guest.GetActorLatestAnimation(cCopy).IdleId == 0x10DEB8);
    // The copy's clip can finish locally before the owner's stop arrives, as in the native trace.
    guest.Actors.at(cCopy).GraphState = "MotionDrivenDialogue";

    party.As(party.Guest(), [&] { guestTalk.PlayerPicks(1); });
    party.Until([&] { return !hostTalk.Speaker && !guestTalk.MenuOpen; }, "the goodbye ends it on both games");
    party.Agree("the NPC's final idle matches before cleanup");
    CHECK(guest.GetActorLatestAnimation(cCopy).IdleId == 0x7F8E4);
    CHECK(guest.RefusedAnimations[cCopy] > 0);
}

// dialogue-options-are-the-hosts: a guest's pick reads in every game's chat under the picker's name.
SCENARIO("A guest's pick is named in every game's chat with the guest's name", "[dialogue]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    struct Said
    {
        void On(const NotifyChatMessageBroadcast& acLine) { Lines.emplace_back(acLine.PlayerName, acLine.ChatMessage); }
        std::vector<std::pair<std::string, std::string>> Lines;
    } hostChat, guestChat;
    entt::scoped_connection hostSink = party.Host().GetDispatcher().sink<NotifyChatMessageBroadcast>().connect<&Said::On>(hostChat);
    entt::scoped_connection guestSink = party.Guest().GetDispatcher().sink<NotifyChatMessageBroadcast>().connect<&Said::On>(guestChat);

    party.As(party.Host(), [&] { host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the guard");
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.Options == std::vector{kNews, kGoodbye}; }, "the guest's menu shows the guard's topics");
    party.As(party.Guest(), [&] { guestTalk.PlayerPicks(0); });
    const std::pair<std::string, std::string> cLine{guest.Name, kNews.Text};
    party.Until([&] { return std::ranges::find(hostChat.Lines, cLine) != hostChat.Lines.end() && std::ranges::find(guestChat.Lines, cLine) != guestChat.Lines.end(); },
                "every game's chat reads the guest's name and its line", [&] {
                    std::string text;
                    for (const auto& [cName, cMessage] : guestChat.Lines)
                        text += std::format("[{}: {}] ", cName, cMessage);
                    return text;
                });
}

SCENARIO("A guest joining mid-conversation talks to the NPC and is in it at its step", "[dialogue][join]")
{
    Party party(2, SmokeWorld, false);
    party.Join(party.Guest(0));
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest(0));
    FakeEngine& late = Party::Engine(party.Guest(1));
    for (World* pGame : {&party.Host(), &party.Guest(0), &party.Guest(1)})
        Topics(*pGame);
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest(0));
    FakeDialogue& lateTalk = Dialogue(party.Guest(1));

    party.As(party.Host(), [&] { host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the guard");
    party.As(party.Guest(0), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.Options == std::vector{kNews, kGoodbye}; }, "the guest talks to the guard");
    party.As(party.Guest(0), [&] { guestTalk.PlayerPicks(0); });
    party.Until([&] { return guestTalk.Options == std::vector{kMore, kGoodbye}; }, "the conversation is at its second step");

    party.Join(party.Guest(1));
    party.Until([&] { return late.CopiesOf(kGuard).size() == 1; }, "the late guest's game has a copy of the guard");
    THEN("its menu stays closed until it talks") CHECK(!lateTalk.MenuOpen);
    party.As(party.Guest(1), [&] { lateTalk.PlayerTalksTo(late.CopiesOf(kGuard)[0]); });
    party.Until([&] { return lateTalk.MenuOpen && lateTalk.Options == std::vector{kMore, kGoodbye}; },
                "talking joins it: the late guest's menu shows the step's list");
    CHECK(hostTalk.Said == std::vector{kNews});

    party.As(party.Guest(1), [&] { lateTalk.PlayerPicks(1); });
    party.Until([&] { return !hostTalk.Speaker && !guestTalk.MenuOpen && !lateTalk.MenuOpen; }, "its goodbye ends it for everyone");
}

SCENARIO("Every menu shows the party's list; a player says only its own options", "[dialogue]")
{
    // Lucan's claw topic: a line for a player holding the claw first, his line for one without it after (TESTopic's
    // first line whose conditions pass); the deal is the host's player's alone, the gift the holder's alone
    // (docs/design/shared-dialogue.md, "The rule").
    const IDialogueBridge::Option cHasClaw{.Topic = 0x1004, .Info = 0x2005, .Text = "I have your claw."};
    const IDialogueBridge::Option cNoClaw{.Topic = 0x1004, .Info = 0x2004, .Text = "About your claw..."};
    const IDialogueBridge::Option cDeal{.Topic = 0x1005, .Info = 0x2006, .Text = "Let's make a deal."};
    const IDialogueBridge::Option cGift{.Topic = 0x1006, .Info = 0x2007, .Text = "A gift for you."};
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    uint32_t holder = 0; // the character holding the claw, as the host's game knows it
    for (FakeDialogue* pTalk : {&hostTalk, &guestTalk})
    {
        pTalk->Greeting = {cHasClaw, cNoClaw, cDeal, cGift, kGoodbye};
        pTalk->After = {{cHasClaw.Topic, {kGoodbye}}, {cDeal.Topic, {kGoodbye}}, {cGift.Topic, {kGoodbye}}, {kGoodbye.Topic, {}}};
        pTalk->Needs[{cHasClaw.Topic, cHasClaw.Info}] = [&holder](uint32_t aPlayer) { return aPlayer == holder; };
        pTalk->Needs[{cGift.Topic, cGift.Info}] = [&holder](uint32_t aPlayer) { return aPlayer == holder; };
        pTalk->Needs[{cDeal.Topic, cDeal.Info}] = [](uint32_t aPlayer) { return aPlayer == 0x14; };
    }
    uint32_t guard = 0;
    party.As(party.Host(), [&] { guard = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of Lucan");
    party.Agree("the games agree on Lucan");
    uint32_t session = 0;
    party.As(party.Guest(), [&] { session = *Utils::GetSessionIdByFormId(FakeEngine::kPlayer); });
    party.As(party.Host(), [&] { holder = Utils::GetFormIdBySessionId(session); });
    const auto cTexts = [](const std::vector<IDialogueBridge::Option>& acOptions) {
        std::vector<std::string> texts;
        for (const auto& cOption : acOptions)
            texts.push_back(cOption.Text);
        return texts;
    };

    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.MenuOpen && guestTalk.Options == std::vector{cHasClaw, kGoodbye, cGift}; },
                "alone in it, the guest's menu has its own lines (the host's order, then its own)");

    party.As(party.Host(), [&] { hostTalk.PlayerTalksTo(guard); });
    party.Until([&] { return hostTalk.MenuOpen && hostTalk.Options.size() == 5 && guestTalk.Options == hostTalk.Options; },
                "the host joins: both menus show the party's list, the same list");
    THEN("both lines of the claw topic, each named for its player; the other's options named (2026-10-30, the user)")
    {
        const auto cTexts0 = cTexts(hostTalk.Options);
        CHECK(cTexts0[0].starts_with("About your claw... ["));
        CHECK(cTexts0[1].starts_with("I have your claw. ["));
        CHECK(cTexts0[0] != cTexts0[1]);
        CHECK(cTexts0[2].starts_with("Let's make a deal. ["));
        CHECK(cTexts0[3] == "Goodbye.");
        CHECK(cTexts0[4].starts_with("A gift for you. ["));
    }

    WHEN("the host presses the guest's gift")
    {
        Notices hostNotices(party.Host()), guestNotices(party.Guest());
        party.As(party.Host(), [&] { hostTalk.PlayerPicks(4); });
        for (int i = 0; i < 20; ++i)
            party.Frame();
        THEN("nothing is said; only the host's chat tells its player why")
        {
            CHECK(hostTalk.Said.empty());
            REQUIRE(hostNotices.Lines.size() == 1);
            CHECK(hostNotices.Lines[0].starts_with("I'm sorry "));
            CHECK(hostNotices.Lines[0].ends_with(", you don't know how to say that."));
            CHECK(guestNotices.Lines.empty());
            // Skyrim: a local refusal left this menu in TOPIC_CLICKED (2026-11-01, Onmund).
            CHECK(hostTalk.MenuOpen);
            CHECK(hostTalk.ListShown);
            CHECK(hostTalk.PickedText.empty());
            CHECK(guestTalk.ListShown);
            CHECK(hostTalk.Highlight == 4u);
            CHECK(guestTalk.Highlight == 4u);
        }
        party.As(party.Host(), [&] { hostTalk.PlayerPicks(0); });
        party.Until([&] { return hostTalk.Said.size() == 1; }, "after refusal the host can say its own option");
        CHECK(hostTalk.Said[0].Info == cNoClaw.Info);
    }
    WHEN("the guest presses its gift")
    {
        party.As(party.Guest(), [&] { guestTalk.PlayerPicks(4); });
        party.Until([&] { return !hostTalk.Said.empty(); }, "the host's game says the gift");
        THEN("it is the guest's line, its script run for the guest's character")
        {
            REQUIRE(hostTalk.Said.size() == 1);
            CHECK((hostTalk.Said[0].Topic == cGift.Topic && hostTalk.Said[0].Info == cGift.Info));
            CHECK(hostTalk.LastLineFor == holder);
        }
    }
    WHEN("the guest presses the host's deal")
    {
        Notices guestNotices(party.Guest());
        party.As(party.Guest(), [&] { guestTalk.PlayerPicks(2); });
        for (int i = 0; i < 20; ++i)
            party.Frame();
        THEN("nothing is said; the guest's chat tells it why")
        {
            CHECK(hostTalk.Said.empty());
            CHECK(guestNotices.Lines.size() == 1);
            CHECK(guestTalk.MenuOpen);
            CHECK(guestTalk.ListShown);
            CHECK(guestTalk.PickedText.empty());
            CHECK(hostTalk.ListShown);
            CHECK(guestTalk.Highlight == 2u);
            CHECK(hostTalk.Highlight == 2u);
        }
        party.As(party.Guest(), [&] { guestTalk.PlayerPicks(4); });
        party.Until([&] { return hostTalk.Said.size() == 1; }, "after refusal the guest can say its own option");
        CHECK(hostTalk.Said[0].Info == cGift.Info);
    }
    WHEN("the host presses the guest's line of the claw topic")
    {
        Notices hostNotices(party.Host());
        party.As(party.Host(), [&] { hostTalk.PlayerPicks(1); });
        for (int i = 0; i < 20; ++i)
            party.Frame();
        THEN("nothing is said: that line is the holder's")
        {
            CHECK(hostTalk.Said.empty());
            CHECK(hostNotices.Lines.size() == 1);
        }
    }
    WHEN("each presses its own line of the claw topic")
    {
        const bool cGuestPicks = GENERATE(true, false);
        party.As(cGuestPicks ? party.Guest() : party.Host(), [&] { (cGuestPicks ? guestTalk : hostTalk).PlayerPicks(cGuestPicks ? 1 : 0); });
        party.Until([&] { return !hostTalk.Said.empty(); }, "the host's game says the pick");
        THEN("its own line of the topic")
        {
            const auto& cOwn = cGuestPicks ? cHasClaw : cNoClaw;
            REQUIRE(hostTalk.Said.size() == 1);
            CHECK((hostTalk.Said[0].Topic == cOwn.Topic && hostTalk.Said[0].Info == cOwn.Info));
        }
    }
}

SCENARIO("A pick takes every menu's list away until the next one, which every menu shows alike", "[dialogue]")
{
    // dialogue-several-questions-deep (2026-10-30): after the host's pick the guest's menu kept the old list, then its
    // engine showed its own once its copy's line ended, for the 27 s Andurs answered; the host's menu showed nothing.
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    hostTalk.LinesTakeTime = true;
    uint32_t guard = 0;
    party.As(party.Host(), [&] { guard = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the guard");
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.MenuOpen && guestTalk.ListShown; }, "the guest's menu opens on the party's list");
    party.As(party.Host(), [&] { hostTalk.PlayerTalksTo(guard); });
    party.Until([&] { return party.Host().ctx().at<DialogueService>().Joined() && hostTalk.ListShown && guestTalk.ListShown &&
                             guestTalk.Options == std::vector{kNews, kGoodbye} &&
                             hostTalk.Options == guestTalk.Options; },
                "both in it, both menus show the party's list", [&] {
                    return std::format("host shown {} {} options, guest shown {} {} options, host menu {}", hostTalk.ListShown,
                                       hostTalk.Options.size(), guestTalk.ListShown, guestTalk.Options.size(), hostTalk.MenuOpen);
                });

    party.As(party.Host(), [&] { hostTalk.PlayerPicks(0); });
    party.Until([&] { return !guestTalk.ListShown; }, "the host's pick takes the guest's list away too", [&] {
        return std::format("host said {}, host shown {}, guest menu {}", hostTalk.Said.size(), hostTalk.ListShown, guestTalk.MenuOpen);
    });
    party.As(party.Guest(), [&] { guestTalk.LineEnds(); }); // its copy's line ends before the host's
    for (int i = 0; i < 20; ++i)
        party.Frame();
    THEN("the guest's engine shows no list of its own while the NPC answers; both menus show the line picked")
    {
        CHECK(!guestTalk.ListShown);
        CHECK(!hostTalk.ListShown);
        CHECK(hostTalk.PickedText == kNews.Text);
        CHECK(guestTalk.PickedText == hostTalk.PickedText);
    }
    party.As(party.Host(), [&] { hostTalk.LineEnds(); });
    party.Until([&] { return hostTalk.ListShown && guestTalk.ListShown && guestTalk.Options == std::vector{kMore, kGoodbye} &&
                             hostTalk.Options == guestTalk.Options; },
                "the NPC has answered: both menus show the next list");
}

SCENARIO("A guest presses through the NPC's line: the host's game moves on, as a press in its own menu does", "[dialogue]")
{
    // Orgnar's answers in the Sleeping Giant (2026-11-03): the host's game runs the line without a menu, so a guest's
    // press only moved its own idle conversation and the line played to its end.
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    hostTalk.LinesTakeTime = true;
    party.As(party.Host(), [&] { host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the guard");
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.MenuOpen && guestTalk.ListShown; }, "the guest's menu opens on the party's list");

    party.As(party.Guest(), [&] { guestTalk.PlayerPicks(0); });
    party.Until([&] { return hostTalk.Said.size() == 1 && !guestTalk.ListShown; }, "the host's NPC answers the guest's pick");
    party.As(party.Guest(), [&] { guestTalk.PlayerSkips(); });
    party.Until([&] { return guestTalk.ListShown && guestTalk.Options == std::vector{kMore, kGoodbye}; },
                "the press ends the host's line: the guest's menu shows the next list", [&] {
                    return std::format("host skips {}, guest skips {}, guest shown {}", hostTalk.Skips, guestTalk.Skips, guestTalk.ListShown);
                });
    CHECK(hostTalk.Skips == 1);
    party.Until([&] { return !guest.LinesStopped.empty(); }, "the guest's copy goes quiet with the host's NPC");
    CHECK(guest.LinesStopped == std::vector{guest.CopiesOf(kGuard)[0]});

    WHEN("the host presses through a line, in its own menu")
    {
        party.As(party.Host(), [&] { hostTalk.PlayerTalksTo(hostTalk.Speaker); });
        party.Until([&] { return party.Host().ctx().at<DialogueService>().Joined() && hostTalk.ListShown; }, "the host joins by talking");
        party.As(party.Host(), [&] { hostTalk.PlayerPicks(0); });
        party.Until([&] { return hostTalk.Said.size() == 2 && !guestTalk.ListShown; }, "the host's NPC answers the host");
        party.As(party.Host(), [&] { hostTalk.PlayerSkips(); });
        party.Until([&] { return guest.LinesStopped.size() == 2; }, "the guest's copy goes quiet too");
        for (int i = 0; i < 20; ++i)
            party.Frame();
        THEN("the host's engine moved once, by its own press")
        {
            CHECK(hostTalk.Skips == 2);
        }
    }

    WHEN("a press crosses the line's own end")
    {
        party.As(party.Guest(), [&] { guestTalk.PlayerPicks(0); });
        party.Until([&] { return hostTalk.Said.size() == 2 && !guestTalk.ListShown; }, "the host's NPC answers again");
        party.As(party.Host(), [&] { hostTalk.LineEnds(); });
        party.As(party.Guest(), [&] { guestTalk.PlayerSkips(); });
        party.Until([&] { return guestTalk.ListShown && guestTalk.Options == std::vector{kGoodbye}; }, "the next list shows");
        for (int i = 0; i < 20; ++i)
            party.Frame();
        THEN("the host's engine is not told to move past a line it no longer says")
        {
            CHECK(hostTalk.Skips == 1);
            CHECK(hostTalk.Speaker != 0);
        }
    }
}

SCENARIO("Barter keeps a guest in the conversation with dialogue suspended", "[dialogue][barter]")
{
    Party party(1, SmokeWorld);
    Topics(party.Host());
    Topics(party.Guest());
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    auto& talk = Dialogue(party.Guest());
    auto& service = party.Guest().ctx().at<DialogueService>();
    uint32_t merchant = 0;
    party.As(party.Host(), [&] { merchant = host.LoadNpc(kGuard, kSmoke); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the merchant arrives");
    party.As(party.Guest(), [&] { talk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return talk.MenuOpen && talk.Options.size() == 2 && service.Joined(); }, "dialogue is joined");
    party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(MenuEvent{"BarterMenu", true}); });
    for (int i = 0; i < 10; ++i)
        party.Frame();
    CHECK_FALSE(talk.MenuOpen);
    CHECK(service.Joined());
    CHECK(talk.Speaker != 0);
    party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(MenuEvent{"BarterMenu", false}); });
    party.Until([&] { return talk.MenuOpen && service.Joined(); }, "closing barter returns to dialogue");
}

SCENARIO("A guest defers the next dialogue list until its personal menu closes", "[dialogue][barter]")
{
    Party party(1, SmokeWorld);
    Topics(party.Host());
    Topics(party.Guest());
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    auto& talk = Dialogue(party.Guest());
    uint32_t merchant = 0;
    party.As(party.Host(), [&] { merchant = host.LoadNpc(kGuard, kSmoke); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the merchant's copy arrives");
    party.As(party.Guest(), [&] { talk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return talk.MenuOpen && talk.Options.size() == 2; }, "dialogue opens");
    Dialogue(party.Host()).OnSaid = [&](const auto&) { talk.PlayerMenuOpen = true; };
    party.As(party.Guest(), [&] { talk.PlayerPicks(0); });
    party.Until([&] { return Dialogue(party.Host()).Said.size() == 1; }, "the host says the picked line");
    for (int i = 0; i < 10; ++i)
        party.Frame();
    CHECK(talk.Options == std::vector{kNews, kGoodbye});
    talk.PlayerMenuOpen = false;
    party.Until([&] { return talk.Options == std::vector{kMore, kGoodbye}; }, "closing barter restores the pending dialogue list");
}

SCENARIO("A picked barter line opens only the trader's game and its Speech stays personal", "[dialogue][barter]")
{
    Party party(2, SmokeWorld);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    auto& other = Party::Engine(party.Guest(1));
    Topics(party.Host());
    Topics(party.Guest());
    auto& hostTalk = Dialogue(party.Host());
    uint32_t merchant = 0;
    party.As(party.Host(), [&] { merchant = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest has the merchant");
    const uint32_t cCopy = guest.CopiesOf(kGuard)[0];
    const bool cGuest = GENERATE(false, true);
    World& picker = cGuest ? party.Guest() : party.Host();
    FakeEngine& trader = Party::Engine(picker);
    FakeDialogue& talk = Dialogue(picker);
    const uint32_t cMerchant = cGuest ? cCopy : merchant;
    party.As(picker, [&] { talk.PlayerTalksTo(cMerchant); });
    party.Until([&] { return talk.MenuOpen && talk.Options.size() == 2; }, "the trader's dialogue opens");
    hostTalk.OnSaid = [&](const auto&) {
        host.RunScript({.Class = "Actor", .Function = "ShowBarterMenu", .Self = LocalForm{merchant}}, hostTalk.LastLineFor);
    };
    party.As(picker, [&] { talk.PlayerPicks(0); });
    party.Until([&] { return trader.BarterMerchant == cMerchant; }, "only the picker opens its local barter menu");
    party.As(picker, [&] {
        trader.RunScript({.Class = "Game", .Function = "AdvanceSkill", .Arguments = {std::string("Speechcraft"), 12.f}},
                         FakeEngine::kPlayer);
    });
    for (int i = 0; i < 10; ++i)
        party.Frame();
    CHECK(trader.RewardExperience[17] == 12.f);
    CHECK((cGuest ? host : guest).BarterMerchant == 0);
    CHECK((cGuest ? host : guest).RewardExperience[17] == 0.f);
    CHECK(other.BarterMerchant == 0);
    CHECK(other.RewardExperience[17] == 0.f);
}

SCENARIO("The host's own pick runs its fragment for its player", "[dialogue][rewards]")
{
    Party party(1, SmokeWorld);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    auto& talk = Dialogue(party.Host());
    uint32_t guard = 0;
    party.As(party.Host(), [&] { guard = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest has the guard");
    party.As(party.Host(), [&] { talk.PlayerTalksTo(guard); });
    party.Until([&] { return party.Host().ctx().at<DialogueService>().Conversation() != 0; }, "the conversation is shared");
    party.Frame();
    talk.OnSaid = [&](const auto&) {
        host.RunScript({.Class = "Game", .Function = "AdvanceSkill", .Arguments = {std::string("Speechcraft"), 10.f}}, talk.LastLineFor);
    };
    party.As(party.Host(), [&] { talk.PlayerPicks(0); });
    // Its menu does not say it: the host's rule names the speaker, then its game says the line.
    party.Until([&] { return !talk.Said.empty(); }, "the host's game says its own pick");
    CHECK(talk.LastLineFor == FakeEngine::kPlayer);
    party.As(party.Host(), [&] { host.TeachesWord(0x13E22); });
    party.Until([&] { return guest.WordsKnown.contains(0x13E22); }, "the guest processed everything before the word marker");
    CHECK(host.RewardExperience[17] == 10.f);
    CHECK(guest.RewardExperience[17] == 0.f);
}

SCENARIO("One highlight for the conversation: a player moving it moves every menu's", "[dialogue]")
{
    Party party(2, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    FakeEngine& other = Party::Engine(party.Guest(1));
    for (World* pGame : {&party.Host(), &party.Guest(), &party.Guest(1)})
    {
        Topics(*pGame);
        Dialogue(*pGame).Greeting = {kNews, kMore, kGoodbye};
    }
    uint32_t guard = 0;
    party.As(party.Host(), [&] { guard = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1 && other.CopiesOf(kGuard).size() == 1; }, "every game has the guard");
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    FakeDialogue& otherTalk = Dialogue(party.Guest(1));
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.MenuOpen && guestTalk.Options.size() == 3; }, "the guest talks to the guard");
    party.As(party.Guest(1), [&] { otherTalk.PlayerTalksTo(other.CopiesOf(kGuard)[0]); });
    party.As(party.Host(), [&] { hostTalk.PlayerTalksTo(guard); });
    party.Until([&] { return otherTalk.MenuOpen && hostTalk.MenuOpen && otherTalk.Options.size() == 3 && hostTalk.Options.size() == 3; },
                "everyone joins");
    for (int i = 0; i < 5; ++i)
        party.Frame();

    party.As(party.Guest(), [&] { guestTalk.PlayerHighlights(2); });
    party.Until([&] { return hostTalk.Highlight == 2u && otherTalk.Highlight == 2u; }, "every menu highlights Goodbye");
    party.As(party.Host(), [&] { hostTalk.PlayerHighlights(1); });
    party.Until([&] { return guestTalk.Highlight == 1u && otherTalk.Highlight == 1u; }, "the host moves everyone's to the next");
    THEN("whoever presses E picks the highlighted option")
    {
        party.As(party.Guest(1), [&] { otherTalk.PlayerPicks(*otherTalk.Highlight); });
        party.Until([&] { return !hostTalk.Said.empty(); }, "the host's game says it");
        CHECK(hostTalk.Said[0].Topic == kMore.Topic);
    }
}

SCENARIO("A quest the host starts in play: its lines show on a guest's menu too", "[dialogue][quests]")
{
    // HousePurchase's line (Skyrim 2026-10-30, party-buys-house-guest): its lines exist only once the quest starts,
    // and a guest's quest is started by the host's state, not the engine.
    constexpr uint32_t kHousePurchase = 0xA7B33;
    const IDialogueBridge::Option cHouse{.Topic = 0xA7B19, .Info = 0xA7B31, .Text = "I'd like to purchase a house in the city."};
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    for (World* pGame : {&party.Host(), &party.Guest()})
    {
        FakeDialogue& talk = Dialogue(*pGame);
        talk.Greeting = {cHouse, kGoodbye};
        talk.After = {{cHouse.Topic, {kGoodbye}}, {kGoodbye.Topic, {}}};
        talk.LineQuest[cHouse.Info] = kHousePurchase;
    }
    uint32_t steward = 0;
    party.As(party.Host(), [&] { steward = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the steward");

    party.As(party.Host(), [&] { host.StartsQuest(kHousePurchase); });
    party.Until([&] { return guest.Quests.contains(kHousePurchase) && guest.Quests.at(kHousePurchase).Flags & 1; },
                "the guest's game runs HousePurchase");
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.MenuOpen && guestTalk.Options == std::vector{cHouse, kGoodbye}; },
                "the guest's menu lists the house line", [&] { return std::format("{} options", guestTalk.Options.size()); });
}

SCENARIO("A guest closes barter and dialogue then trades with the same merchant again", "[dialogue][barter][barter-reopen]")
{
    Party party(1, SmokeWorld);
    Topics(party.Host());
    Topics(party.Guest());
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    auto& talk = Dialogue(party.Guest());
    auto& service = party.Guest().ctx().at<DialogueService>();
    uint32_t merchant = 0;
    party.As(party.Host(), [&] { merchant = host.LoadNpc(kGuard, kSmoke); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the merchant arrives");
    const auto cCopy = guest.CopiesOf(kGuard)[0];
    for (int trade = 0; trade < 2; ++trade)
    {
        party.As(party.Guest(), [&] { talk.PlayerTalksTo(cCopy); });
        party.Until([&] { return talk.MenuOpen && talk.ListShown && service.Joined(); }, "the guest can pick a merchant line");
        party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(MenuEvent{"BarterMenu", true}); });
        party.Until([&] { return !talk.MenuOpen; }, "barter suspends dialogue");
        CHECK(talk.Speaker == cCopy);
        party.As(party.Guest(), [&] { party.Guest().GetDispatcher().trigger(MenuEvent{"BarterMenu", false}); });
        party.Until([&] { return talk.MenuOpen && talk.ListShown && talk.AllowProgress && service.Joined(); },
                    "the returned dialogue accepts another choice");
        party.As(party.Guest(), [&] { talk.PlayerPicks(0); });
        party.Until([&] { return Dialogue(party.Host()).Said.size() == static_cast<size_t>(trade + 1) && talk.ListShown &&
                                talk.Options == std::vector{kMore, kGoodbye}; },
                    "the next choice is said once and another usable list returns");
        party.Frame(); // the returned dialogue has reached the engine before the player leaves
        party.As(party.Guest(), [&] { talk.PlayerLeaves(); });
        party.Until([&] { return !service.Conversation() && Dialogue(party.Host()).Speaker == 0; }, "the party conversation ends");
        CHECK(talk.Speaker == 0);
    }
}

SCENARIO("An NPC in conversation looks at the player talking to it, on every game", "[dialogue][ai][headtrack]")
{
    // npc-looks-at-guest-talker: the host's engine writes its own player in the slot (39465); a copy takes its owner's
    // (re/systems/dialogue.md, Who the speaker looks at).
    Party party(1, SmokeWorld);
    Topics(party.Host());
    Topics(party.Guest());
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    auto& talk = Dialogue(party.Guest());
    auto& hostTalk = Dialogue(party.Host());
    uint32_t npc = 0;
    party.As(party.Host(), [&] { npc = host.LoadNpc(kGuard, kSmoke); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest has the NPC");
    const auto cCopy = guest.CopiesOf(kGuard)[0];
    const auto cPlayerCopy = [](const FakeEngine& acEngine) {
        for (const auto& [cId, cActor] : acEngine.Actors)
            if (cActor.Copy && cActor.Player)
                return cId;
        return 0u;
    };
    const auto cDialogueSlot = [](const FakeEngine& acEngine, uint32_t aActor) {
        return acEngine.GetActorAiFields(aActor).HeadTrackIds[FakeEngine::kDialogueHeadTrack];
    };
    const auto cSlots = [&] {
        return std::format("host's NPC {:X}, guest's copy {:X}", cDialogueSlot(host, npc), cDialogueSlot(guest, cCopy));
    };

    party.As(party.Guest(), [&] { talk.PlayerTalksTo(cCopy); });
    party.Until([&] { return cPlayerCopy(host) && cDialogueSlot(host, npc) == cPlayerCopy(host); },
                "the host's NPC looks at the guest's character", cSlots);
    party.Until([&] { return cDialogueSlot(guest, cCopy) == FakeEngine::kPlayer; },
                "the copy looks at the guest's own player", cSlots);

    party.Until([&] { return talk.MenuOpen && talk.ListShown; }, "the guest's menu opens on the party's list");
    party.As(party.Host(), [&] { hostTalk.PlayerTalksTo(npc); });
    party.Until([&] { return party.Host().ctx().at<DialogueService>().Joined() && hostTalk.ListShown && talk.ListShown; },
                "the host joins");
    party.As(party.Host(), [&] { hostTalk.PlayerPicks(0); });
    party.Until([&] { return cDialogueSlot(host, npc) == FakeEngine::kPlayer && cPlayerCopy(guest) &&
                             cDialogueSlot(guest, cCopy) == cPlayerCopy(guest); },
                "the host picks: every game's NPC looks at the host's player", cSlots);

    party.Until([&] { return talk.ListShown && talk.Options == std::vector{kMore, kGoodbye}; }, "the guest has the next list");
    party.As(party.Guest(), [&] { talk.PlayerPicks(0); });
    party.Until([&] { return cDialogueSlot(host, npc) == cPlayerCopy(host) && cDialogueSlot(guest, cCopy) == FakeEngine::kPlayer; },
                "the guest picks: every game's NPC looks at the guest again", cSlots);

    party.As(party.Guest(), [&] { talk.PlayerLeaves(); });
    party.As(party.Host(), [&] { hostTalk.PlayerLeaves(); });
    party.Until([&] { return cDialogueSlot(host, npc) == 0; }, "the host's NPC looks away once the conversation ends", cSlots);
    party.Until([&] { return cDialogueSlot(guest, cCopy) == 0; }, "the copy looks away too", cSlots);
}

SCENARIO("The player an NPC faces leaves the conversation: it turns to someone still in it", "[dialogue][ai][headtrack]")
{
    Party party(2, SmokeWorld);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    auto& other = Party::Engine(party.Guest(1));
    for (World* pGame : {&party.Host(), &party.Guest(), &party.Guest(1)})
        Topics(*pGame);
    auto& guestTalk = Dialogue(party.Guest());
    auto& otherTalk = Dialogue(party.Guest(1));
    uint32_t npc = 0;
    party.As(party.Host(), [&] { npc = host.LoadNpc(kGuard, kSmoke); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1 && other.CopiesOf(kGuard).size() == 1; }, "every game has the NPC");
    // That guest's player on the host's game.
    const auto cCharacter = [&](World& aGuest) {
        uint32_t character = 0;
        party.As(aGuest, [&] { character = Utils::GetSessionIdByFormId(FakeEngine::kPlayer).value_or(0); });
        party.As(party.Host(), [&] { character = character ? Utils::GetFormIdBySessionId(character) : 0; });
        return character;
    };
    uint32_t guestCharacter = 0, otherCharacter = 0;
    party.Until([&] { return (guestCharacter = cCharacter(party.Guest())) && (otherCharacter = cCharacter(party.Guest(1))); },
                "the host's game has both guests' characters");
    const auto cDialogueSlot = [](const FakeEngine& acEngine, uint32_t aActor) {
        return acEngine.GetActorAiFields(aActor).HeadTrackIds[FakeEngine::kDialogueHeadTrack];
    };
    const auto cOtherCopy = other.CopiesOf(kGuard)[0];

    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.MenuOpen && guestTalk.ListShown; }, "the guest talks to the NPC");
    party.As(party.Guest(1), [&] { otherTalk.PlayerTalksTo(cOtherCopy); });
    party.Until([&] { return otherTalk.MenuOpen && otherTalk.ListShown && party.Guest(1).ctx().at<DialogueService>().Joined(); },
                "the other guest joins");
    party.Until([&] { return cDialogueSlot(host, npc) == guestCharacter; }, "the NPC faces the guest who started it");

    party.As(party.Guest(), [&] { guestTalk.PlayerLeaves(); });
    party.Until([&] { return cDialogueSlot(host, npc) == otherCharacter && cDialogueSlot(other, cOtherCopy) == FakeEngine::kPlayer; },
                "it turns to the other guest, on every game", [&] {
                    return std::format("host's NPC {:X} (guest {:X}, other {:X}), the other guest's copy {:X}", cDialogueSlot(host, npc),
                                       guestCharacter, otherCharacter, cDialogueSlot(other, cOtherCopy));
                });
}

SCENARIO("A guest's crosshair takes an NPC copy seated in its furniture, as the host's takes the NPC", "[dialogue][copies][crosshair]")
{
    constexpr uint8_t cSeatedLayer = 33; // biped, no controller: where 40063 puts a seated actor's bodies
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    uint32_t npc = 0;
    party.As(party.Host(), [&] { npc = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the NPC");
    const uint32_t cCopy = guest.CopiesOf(kGuard)[0];
    auto& copy = guest.Actors.at(cCopy);
    REQUIRE(guest.CrosshairTakes(cCopy));

    // The host's AI seats it (Lucan leaning on his counter, 2026-11-08): capsule off, its bodies in the world (40063).
    auto& owner = host.Actors.at(npc);
    owner.InFurniture = true;
    owner.Collides = false;
    owner.BodiesLayer = cSeatedLayer;
    owner.GraphsStepPhysics = false;
    copy.InFurniture = true; // its sit state, from its owner's replayed actions
    REQUIRE(host.CrosshairTakes(npc));
    REQUIRE(!host.BodiesDriven(npc));
    party.Until([&] { return !copy.Collides && copy.BodiesLayer == cSeatedLayer; }, "the copy's capsule and bodies follow its owner's");
    CHECK(guest.CrosshairTakes(cCopy));
    CHECK_FALSE(guest.BodiesDriven(cCopy)); // keyframed in the pose, as its owner's (2026-11-09: driven, they went dynamic)

    // Up again: its bodies leave the world with its owner's, and its capsule takes the crosshair.
    owner.InFurniture = false;
    owner.Collides = true;
    owner.BodiesLayer = 0;
    owner.GraphsStepPhysics = true;
    copy.InFurniture = false;
    party.Until([&] { return copy.BodiesLayer == 0 && copy.GraphsStepPhysics && copy.Collides; },
                "the standing copy's bodies are out of the world, its graphs and capsule as before");
    CHECK(guest.CrosshairTakes(cCopy));
}

SCENARIO("A guest talks to an NPC with nothing to say: the host's game opens nothing, and the guest is told", "[dialogue]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    ChatLines chat(party.Guest());

    uint32_t npc = 0;
    party.As(party.Host(), [&] { npc = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the NPC");
    const uint32_t cCopy = guest.CopiesOf(kGuard)[0];

    // Hilde in Riverwood (2026-11-08, the duo): the host's game starts the guest's ask, and its engine opens nothing.
    bool hasTopics = false;
    hostTalk.HasTopics = [&](uint32_t aActor) { return aActor != npc || hasTopics; };
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(cCopy); });
    party.Until([&] { return chat.Has("They have nothing to say."); }, "the guest is told the NPC has nothing to say");
    CHECK(!hostTalk.Speaker);
    CHECK(!guestTalk.MenuOpen);

    // Answered, the guest's next ask is its own: once the NPC has topics, it opens.
    hasTopics = true;
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(cCopy); });
    party.Until([&] { return guestTalk.MenuOpen && guestTalk.Speaker == cCopy && hostTalk.Speaker == npc; },
                "the guest's next ask opens the conversation");
}

SCENARIO("A guest talks to an NPC from behind it: its body turns to the guest, on every game", "[dialogue][ai][headtrack]")
{
    // npc-turns-body-to-guest-talker: talking to this game's player, the body turns only to it (38011); the host's
    // game runs a guest's conversation with its own player (re/systems/dialogue.md, Who the speaker looks at).
    Party party(1, SmokeWorld);
    Topics(party.Host());
    Topics(party.Guest());
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    auto& talk = Dialogue(party.Guest());
    uint32_t npc = 0;
    party.As(party.Host(), [&] { npc = host.LoadNpc(kGuard, kSmoke, {0.f, 100.f, 0.f}); });
    host.Actors.at(npc).Rotation[2] = 0.f; // facing north, away from the guest
    party.As(party.Guest(), [&] {
        guest.Actors.at(FakeEngine::kPlayer).Position[0] = 0.f;
        guest.Actors.at(FakeEngine::kPlayer).Position[1] = 0.f;
    });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest has the NPC");
    const auto cCopy = guest.CopiesOf(kGuard)[0];
    const auto cBehind = [](float aHeading) { return std::abs(std::remainder(aHeading - 3.14159265f, 6.28318531f)) < 0.2f; };
    const auto cHeadings = [&] {
        return std::format("host's NPC {:.2f}, guest's copy {:.2f}", host.Actors.at(npc).Rotation[2], guest.Actors.at(cCopy).Rotation[2]);
    };
    party.Until([&] { return std::abs(guest.Actors.at(cCopy).Rotation[2]) < 0.2f; }, "the copy faces north too", cHeadings);

    party.As(party.Guest(), [&] { talk.PlayerTalksTo(cCopy); });
    party.Until([&] { return cBehind(host.Actors.at(npc).Rotation[2]); }, "the host's NPC turns its body to the guest", cHeadings);
    party.Until([&] { return cBehind(guest.Actors.at(cCopy).Rotation[2]); }, "the copy turns with it", cHeadings);
}

SCENARIO("A player's character offers no prompt to the other players, on every game", "[dialogue][copies][crosshair]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());

    uint32_t npc = 0;
    party.As(party.Host(), [&] { npc = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1 && GameTest::PlayerCopy(host) && GameTest::PlayerCopy(guest); },
                "each game has the other player's character and the guest a copy of the NPC");
    const uint32_t cGuestsCharacter = GameTest::PlayerCopy(host);
    const uint32_t cHostsCharacter = GameTest::PlayerCopy(guest);

    // Duo, 2026-11-23 (no-prompt-over-players): each game's prompt over the other player read "Talk\nPrisoner".
    THEN("neither game shows a prompt over the other player, dead or sneaking either; an NPC's still does")
    {
        CHECK(hostTalk.ActivateText(cGuestsCharacter).empty());
        CHECK(guestTalk.ActivateText(cHostsCharacter).empty());
        CHECK(guestTalk.ActivateText(cHostsCharacter, false, true).empty()); // was Pickpocket (duo, 2026-11-23)
        CHECK(guestTalk.ActivateText(cHostsCharacter, true).empty());        // was Search
        CHECK(hostTalk.ActivateText(npc) == "Talk");
        CHECK(guestTalk.ActivateText(guest.CopiesOf(kGuard)[0]) == "Talk");
        CHECK(guestTalk.ActivateText(guest.CopiesOf(kGuard)[0], false, true) == "Pickpocket");
    }

    party.As(party.Host(), [&] { hostTalk.PlayerTalksTo(cGuestsCharacter); });
    CHECK(!hostTalk.Speaker);
    // The guest's ask, had it gone, reaches the host's game before the next one (the host's rule refuses it anyway).
    Starts starts(party.Host());
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(cHostsCharacter); });
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.MenuOpen && hostTalk.Speaker == npc; },
                "the guest's talk to the NPC opens, the one to the host's player having started nothing");
    CHECK(guestTalk.Speaker == guest.CopiesOf(kGuard)[0]);
    CHECK(starts.Npcs.size() == 1); // the guard's ask alone
}

SCENARIO("A courier's force greet continues on its own: no menu offers its hidden next line", "[dialogue][force-greet]")
{
    // The courier (WICourier, playtest 2026-11-27): WICourierTopic 39F79 and the delivery 3DF63 are Invisible Continue
    // lines, the delivery's choice its own topic, in a blocking branch; the goodbye 39F81 ends it (dialogue.md).
    constexpr uint32_t cCourierBase = 0x39F6A, cGreeting = 0x39F79;
    const IDialogueBridge::Option cDelivery{.Topic = 0x39F6C, .Info = 0x3DF63, .Text = "(Invisible Continues Linked to Self)"};
    const IDialogueBridge::Option cGoodbye{.Topic = 0x39F6C, .Info = 0x39F81, .Text = "(Invisible Continues Linked to Self)"};
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    for (auto* game : {&party.Host(), &party.Guest()})
    {
        auto& talk = Dialogue(*game);
        talk.Greeting = {cDelivery, cGoodbye};
        talk.GreetingInfo = cGreeting;
        talk.InvisibleContinue = {cGreeting, cDelivery.Info};
        talk.Goodbyes = {cGoodbye.Info};
        talk.After = {{cDelivery.Topic, {cDelivery, cGoodbye}}};
        // One letter to deliver: its line passes until said.
        talk.Needs[{cDelivery.Topic, cDelivery.Info}] = [&talk, cDelivery](uint32_t) { return std::ranges::count(talk.Said, cDelivery) == 0; };
    }
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());

    uint32_t courier = 0;
    party.As(party.Host(), [&] { courier = host.LoadNpc(cCourierBase, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(cCourierBase).size() == 1; }, "the guest's game has a copy of the courier");

    party.As(party.Host(), [&] { hostTalk.NpcGreets(courier); });
    party.Until([&] { return hostTalk.MenuOpen && guestTalk.MenuOpen; }, "the courier's greeting opens every menu");
    // Long enough for the host's step list to reach every menu, had it been sent.
    for (const auto cEnd = GameClock::Now() + std::chrono::milliseconds(300); GameClock::Now() < cEnd;)
    {
        party.Frame();
        INFO("host's menu: " << hostTalk.Options.size() << " options, guest's: " << guestTalk.Options.size());
        REQUIRE(!hostTalk.ListShown);
        REQUIRE(!guestTalk.ListShown);
    }

    // The guest presses through the greeting: the host's engine moves on to the delivery, as its own press would.
    party.As(party.Guest(), [&] { guestTalk.PlayerSkips(); });
    party.Until([&] { return hostTalk.Said == std::vector{cDelivery}; }, "the host's engine says the delivery itself");
    CHECK(!hostTalk.ListShown);
    party.As(party.Host(), [&] { hostTalk.LineEnds(); });
    CHECK(hostTalk.Said == std::vector{cDelivery, cGoodbye});
    party.Until([&] { return !hostTalk.Speaker && !guestTalk.MenuOpen; }, "the courier's goodbye ends it on both games");
}

SCENARIO("A greeting that continues on its own but shows its list: every menu shows it", "[dialogue][force-greet]")
{
    // Barbas's DA03BarbasGreet (INFO 1C4D9): flags 0x40, its branch not blocking, so 35282 shows the list during it.
    constexpr uint32_t cGreeting = 0x1C4D9;
    const IDialogueBridge::Option cNext{.Topic = 0x1C4DA, .Info = 0x1C4DB, .Text = "What do you want?"};
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    for (auto* game : {&party.Host(), &party.Guest()})
    {
        auto& talk = Dialogue(*game);
        talk.Greeting = {cNext};
        talk.GreetingInfo = cGreeting;
        talk.InvisibleContinue = {cGreeting};
        talk.GreetingBlocks = false;
        talk.After = {{cNext.Topic, {}}};
    }
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    uint32_t npc = 0;
    party.As(party.Host(), [&] { npc = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the NPC");
    party.As(party.Host(), [&] { hostTalk.NpcGreets(npc); });
    party.Until([&] { return guestTalk.ListShown && guestTalk.Options == std::vector{cNext}; },
                "the guest's menu shows the list the host's engine shows");
}

SCENARIO("A guest's goodbye with an end script (Follow me): the conversation ends once its script returns, for everyone",
         "[dialogue][followers]")
{
    // "Follow me. I need your help." (B0EE6, info B0EE9): a goodbye whose end fragment recruits (SetFollower). The
    // engine shuts it only after TopicResultCallBack (25644), the fragment run for the picker (dialogue.md).
    const IDialogueBridge::Option cFollowMe{.Topic = 0xB0EE6, .Info = 0xB0EE9, .Text = "Follow me. I need your help."};
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    for (auto* game : {&party.Host(), &party.Guest()})
    {
        auto& talk = Dialogue(*game);
        talk.Greeting = {cFollowMe, kGoodbye};
        talk.After = {{cFollowMe.Topic, {}}, {kGoodbye.Topic, {}}};
        talk.Goodbyes = {cFollowMe.Info};
        talk.EndScripts = {cFollowMe.Info};
        talk.LinesTakeTime = true;
    }
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    uint32_t recruitedFor = 0;
    hostTalk.OnEndScript = [&](const IDialogueBridge::Option&, uint32_t aFor) { recruitedFor = aFor; };

    party.As(party.Host(), [&] { host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of Lydia");
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.MenuOpen && guestTalk.ListShown; }, "the guest's menu opens on the party's list");
    uint32_t session = 0, character = 0;
    party.As(party.Guest(), [&] { session = *Utils::GetSessionIdByFormId(FakeEngine::kPlayer); });
    party.As(party.Host(), [&] { character = Utils::GetFormIdBySessionId(session); });
    REQUIRE(character != 0);

    party.As(party.Guest(), [&] { guestTalk.PlayerPicks(0); });
    party.Until([&] { return hostTalk.Said == std::vector{cFollowMe}; }, "the host's game says the guest's recruit line");
    party.As(party.Host(), [&] { hostTalk.LineEnds(); });
    for (int i = 0; i < 20; ++i)
        party.Frame();
    THEN("its end script still running holds the conversation, as the engine does")
    {
        CHECK(hostTalk.ScriptPending());
        CHECK(hostTalk.Speaker != 0);
        CHECK(guestTalk.MenuOpen);
    }

    party.As(party.Host(), [&] { hostTalk.ScriptReturns(); });
    party.Until([&] { return !hostTalk.Speaker && !guestTalk.MenuOpen; }, "the script returned: the goodbye ends it on both games");
    CHECK(recruitedFor == character);
}

// follower-hireling: the guest's menu opened on its copy, the copy's refused greeting armed nothing (measured), and the
// list held for the party's showed with no voice ready: the SWF took no pick (dialogue.md, "A held list's voice ready").
SCENARIO("A guest's menu takes a pick once the party's list shows, though its copy's greeting armed nothing", "[dialogue]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    guestTalk.GreetingArms = false;
    guestTalk.VoiceReadyLockMs = 750;
    party.As(party.Host(), [&] { host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the guard");

    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.MenuOpen && guestTalk.ListShown && guestTalk.Options == std::vector{kNews, kGoodbye}; },
                "the guest's menu shows the party's list");
    party.Until([&] { return guestTalk.AllowProgress; }, "the guest's menu takes a pick 750 ms after the list shows",
                [&] { return std::format("voice readies {}", guestTalk.VoiceReadies); });
    party.As(party.Guest(), [&] { guestTalk.PlayerPicks(0); });
    party.Until([&] { return hostTalk.Said == std::vector{kNews}; }, "the host's game says the guest's pick");
}

// dialogue-question-answered-by-who-can: the guest's own engine ended its copy's line, showed nothing new (the menu held
// the party's list) and its voice ready locked the menu for 750 ms: the guest's E went nowhere.
SCENARIO("A guest's engine ending its copy's line leaves the party's list taking picks", "[dialogue]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    guestTalk.VoiceReadyLockMs = 750;
    party.As(party.Host(), [&] { host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the guard");
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.ListShown && guestTalk.AllowProgress; }, "the guest's menu takes a pick on the party's list");

    party.As(party.Guest(), [&] { guestTalk.LineEnds(); }); // its engine's line on the copy ends: 35285 shows, voice ready
    THEN("the menu still takes a pick") CHECK(guestTalk.AllowProgress);
    party.As(party.Guest(), [&] { guestTalk.PlayerPicks(0); });
    party.Until([&] { return hostTalk.Said == std::vector{kNews}; }, "the host's game says the guest's pick");
}

// dialogue-guest-barter-return-accepts-choice: the host's build after a greeting (35285) rolled a random topic's other
// line, the same row on the guest's menu.
SCENARIO("A topic's other line in the host's next list leaves the guest's menu taking picks", "[dialogue]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    guestTalk.VoiceReadyLockMs = 750;
    party.As(party.Host(), [&] { host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the guard");
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.ListShown && guestTalk.AllowProgress; }, "the guest's menu takes a pick on the party's list");

    const IDialogueBridge::Option cNewsOther{.Topic = kNews.Topic, .Info = 0x2004, .Text = kNews.Text};
    const uint32_t cArmed = guestTalk.VoiceReadies;
    party.As(party.Host(), [&] { hostTalk.RebuildOptions({cNewsOther, kGoodbye}); });
    party.Until([&] { return !guestTalk.Options.empty() && guestTalk.Options[0].Info == cNewsOther.Info; },
                "the guest's menu holds the topic's other line");
    THEN("the menu shows the same texts and still takes a pick")
    {
        CHECK(guestTalk.VoiceReadies == cArmed);
        CHECK(guestTalk.AllowProgress);
    }
    party.As(party.Guest(), [&] { guestTalk.PlayerPicks(0); });
    party.Until([&] { return !hostTalk.Said.empty(); }, "the host's game says the guest's pick");
    CHECK((hostTalk.Said[0].Topic == cNewsOther.Topic && hostTalk.Said[0].Info == cNewsOther.Info));
}

// A row the guest's menu draws otherwise is refilled: the topic's new line said here before (grey, 35254's neverSaid),
// or a line this game cannot build (the row goes, and a click on it would pick the next).
SCENARIO("A topic's other line that changes the guest's rows refills its menu", "[dialogue]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    party.As(party.Host(), [&] { host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the guard");
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.ListShown && guestTalk.Options == std::vector{kNews, kGoodbye}; }, "the guest's menu shows the party's list");

    const IDialogueBridge::Option cSaid{.Topic = kNews.Topic, .Info = 0x2004, .Text = kNews.Text};
    guestTalk.Said.push_back(cSaid);
    uint32_t armed = guestTalk.VoiceReadies;
    party.As(party.Host(), [&] { hostTalk.RebuildOptions({cSaid, kGoodbye}); });
    party.Until([&] { return guestTalk.VoiceReadies > armed; }, "a line said here before: the row turns grey, the menu refills");

    constexpr uint32_t cQuest = 0x7001;
    const IDialogueBridge::Option cMissing{.Topic = kNews.Topic, .Info = 0x2005, .Text = kNews.Text};
    guestTalk.LineQuest[cMissing.Info] = cQuest;
    guestTalk.DialogueLoaded = [](uint32_t aQuest) { return aQuest != cQuest; };
    armed = guestTalk.VoiceReadies;
    party.As(party.Host(), [&] { hostTalk.RebuildOptions({cMissing, kGoodbye}); });
    party.Until([&] { return guestTalk.VoiceReadies > armed && guestTalk.Options == std::vector{kGoodbye}; },
                "a line the guest cannot build: its row goes, the menu refills");
}

// dialogue-refused-start: the guest's copy holds its owner's fight (copy combat groups), and its engine's activation
// ignores an actor in combat (24715 at 0x1403c08c9), as the host's does: no ask, no menu, the host's game stays out.
SCENARIO("A guest talking to the copy of a fighting NPC starts nothing, as the host's player talking to it", "[dialogue]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    uint32_t guard = 0, foe = 0;
    party.As(party.Host(), [&] {
        guard = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f});
        foe = host.LoadNpc(kFoe, kSmoke, {60.f, 40.f, 0.f});
        host.Fights(guard, foe);
    });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1 && guest.GetActorAiFields(guest.CopiesOf(kGuard)[0]).CombatState != 0; },
                "the guest's copy of the guard holds its fight");

    Starts starts(party.Host());
    party.As(party.Host(), [&] { hostTalk.PlayerTalksTo(guard); });
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    for (int i = 0; i < 60; ++i)
        party.Frame();
    THEN("neither game talks, and the guest asks nothing")
    {
        CHECK_FALSE(guestTalk.MenuOpen);
        CHECK_FALSE(hostTalk.MenuOpen);
        CHECK(hostTalk.Speaker == 0);
        CHECK(starts.Npcs.empty());
    }

    party.As(party.Host(), [&] { host.Fights(guard, 0); });
    party.Until([&] { return guest.GetActorAiFields(guest.CopiesOf(kGuard)[0]).CombatState == 0; }, "the copy's fight ends");
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return guestTalk.MenuOpen && guestTalk.ListShown; }, "the guest's menu opens once the fight is over");
    CHECK(starts.Npcs.size() == 1);
}

// dialogue-lucan-claw-under-stress (measured 2026-12-04): the host's E landed after its engine started the guest's
// conversation and before the open told its service of it: the host's engine talked again (Lucan's greeting said
// twice) and no menu opened.
SCENARIO("The host talking as a guest's conversation starts joins it", "[dialogue]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    FakeDialogue& hostTalk = Dialogue(party.Host());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    uint32_t guard = 0;
    party.As(party.Host(), [&] { guard = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the guard");

    uint32_t greetings = 0;
    hostTalk.OnGreeting = [&] { ++greetings; };
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    party.Until([&] { return hostTalk.Speaker == guard; }, "the host's engine runs the guest's conversation");
    REQUIRE(party.Host().ctx().at<DialogueService>().Conversation() == 0); // the open is still on its way
    party.As(party.Host(), [&] { hostTalk.PlayerTalksTo(guard); });
    party.Until([&] { return hostTalk.MenuOpen && party.Host().ctx().at<DialogueService>().Joined(); }, "the host joins");
    CHECK(greetings == 1);
}

// A skipped show's voice ready inside a running lock would restart it: a press just after the first lock's end is lost
// on a list that did not change (DialogueMenu.as StartProgressTimer clears and restarts its interval).
SCENARIO("A guest's engine ending its copy's line during the menu's lock leaves the lock's end where it was", "[dialogue]")
{
    Party party(1, SmokeWorld);
    FakeEngine& host = Party::Engine(party.Host());
    FakeEngine& guest = Party::Engine(party.Guest());
    Topics(party.Host());
    Topics(party.Guest());
    FakeDialogue& guestTalk = Dialogue(party.Guest());
    guestTalk.GreetingArms = false;
    guestTalk.VoiceReadyLockMs = 750;
    party.As(party.Host(), [&] { host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
    party.Until([&] { return guest.CopiesOf(kGuard).size() == 1; }, "the guest's game has a copy of the guard");
    party.As(party.Guest(), [&] { guestTalk.PlayerTalksTo(guest.CopiesOf(kGuard)[0]); });
    const uint32_t cArmed = guestTalk.VoiceReadies;
    party.Until([&] { return guestTalk.ListShown && guestTalk.VoiceReadies > cArmed; }, "the party's list shows, its lock starts");
    const GameClock::Point cLocked = GameClock::Now();

    while (GameClock::Now() < cLocked + std::chrono::milliseconds(700))
        party.Frame();
    REQUIRE_FALSE(guestTalk.AllowProgress);
    party.As(party.Guest(), [&] { guestTalk.LineEnds(); }); // the engine's show, skipped: the menu shows the list
    while (GameClock::Now() < cLocked + std::chrono::milliseconds(800))
        party.Frame();
    THEN("the menu takes a pick at the first lock's end") CHECK(guestTalk.AllowProgress);
}
