#include "FakeDialogue.h"
#include "Fixtures.h"
#include <items/ContainerTransfers.h>
#include <characters/ActorAddedEvent.h>
#include <core/MenuEvent.h>
#include <followers/Records.h>
#include <join/SaveService.h>
#include <core/SessionIds.h>
#include <death/DeathService.h>
#include <dialogue/DialogueService.h>
#include <Structs/SessionMessages.h>

namespace
{
constexpr uint32_t kCell = 0x31D2E;
constexpr uint32_t kLydia = 0xA2C8E;
constexpr uint32_t kPick = 0xA;
uint32_t Character(Party& aParty, World& aGame)
{
    uint32_t id{};
    aParty.As(aGame, [&] { id = Utils::GetSessionIdByFormId(FakeEngine::kPlayer).value_or(0); });
    REQUIRE(id);
    return id;
}
// The chat lines the host's rules send this game (NotifyChatMessageBroadcast).
struct ChatLines
{
    explicit ChatLines(World& aGame) { aGame.GetDispatcher().sink<NotifyChatMessageBroadcast>().connect<&ChatLines::On>(*this); }
    void On(const NotifyChatMessageBroadcast& acLine) { Lines.push_back(acLine.ChatMessage); }
    std::vector<std::string> Lines;
};
} // namespace

SCENARIO("A follower already in the host's loaded world survives hosting", "[followers][actors]")
{
    World world(MakeFakeEngine());
    SetCurrentWorld(&world);
    auto& engine = Party::Engine(world);
    SmokeWorld(engine);
    const uint32_t cFollower = engine.LoadNpc(kLydia, kCell);
    engine.PartyFollowers.push_back({cFollower});
    world.GetDispatcher().trigger(ActorAddedEvent{cFollower});
    REQUIRE(world.GetHostService().StartHosting(0));
    world.GetTransport().ConnectLocal(*world.GetHostService().GetNetwork());
    const auto cUntil = GameClock::Now() + std::chrono::seconds(2);
    while (!world.GetTransport().IsOnline() && GameClock::Now() < cUntil)
        world.Update();
    REQUIRE(world.GetTransport().IsOnline());
    CHECK(engine.Actors.contains(cFollower));
}

// The follower's trade line, as vanilla's: its fragment opens the speaker's inventory (Actor.OpenInventory 54728) for
// the player who picked it; PickerMenus opens it on that player's game, one player at a time (HostPickerMenus).
SCENARIO("Three players share a follower while its pathing anchor and trade inventory belong to their pickers",
         "[followers][items][picker-menus]")
{
    const IDialogueBridge::Option cTrade{.Topic = 0x1101, .Info = 0x2101, .Text = "Let's trade."};
    const IDialogueBridge::Option cGoodbye{.Topic = 0x1102, .Info = 0x2102, .Text = "Goodbye."};
    Party party(2, SmokeWorld);
    party.Agree("all three players are present");
    auto& host = Party::Engine(party.Host());
    auto& first = Party::Engine(party.Guest());
    auto& second = Party::Engine(party.Guest(1));
    for (World* pGame : {&party.Host(), &party.Guest(), &party.Guest(1)})
    {
        auto& talk = pGame->ctx().at<FakeDialogue&>();
        talk.Greeting = {cTrade, cGoodbye};
        talk.After = {{cTrade.Topic, {cGoodbye}}, {cGoodbye.Topic, {}}};
    }
    const uint32_t cFirst = Character(party, party.Guest());
    const uint32_t cSecond = Character(party, party.Guest(1));
    uint32_t npc{};
    party.As(party.Host(), [&] {
        npc = host.LoadNpc(kLydia, kCell);
        host.GetsItem(npc, kPick, 3);
        host.PartyFollowers.push_back({npc});
        host.FollowerOrders.push_back({npc, cFirst, Followers::Command::Recruit});
    });
    party.Until(
        [&] {
            return !host.FollowerTargets.empty() && host.FollowerTargets[0].Character == cFirst &&
                   first.CopiesOf(kLydia).size() == 1 && second.CopiesOf(kLydia).size() == 1;
        },
        "the first guest recruits and both guests see the host's follower");
    const uint32_t cCopy = second.CopiesOf(kLydia)[0];
    auto& hostTalk = party.Host().ctx().at<FakeDialogue&>();
    hostTalk.OnSaid = [&](const IDialogueBridge::Option& acSaid) {
        if (acSaid.Topic == cTrade.Topic)
            host.RunScript({.Class = "Actor", .Function = "OpenInventory", .Self = LocalForm{npc}}, hostTalk.LastLineFor);
    };
    // The first guest's trade line, as the host's game runs it for that guest's character.
    const auto cFirstTrades = [&] {
        party.As(party.Host(), [&] {
            host.RunScript({.Class = "Actor", .Function = "OpenInventory", .Self = LocalForm{npc}}, Utils::GetFormIdBySessionId(cFirst));
        });
    };
    ChatLines firstChat(party.Guest());
    long told = 0;
    const auto cInUseForFirst = [&] {
        cFirstTrades();
        ++told;
        party.Until([&] { return std::ranges::count(firstChat.Lines, "Another player is using that.") == told; },
                    "the first guest is told the follower is in use");
        CHECK(first.InventoryOpen == 0);
    };
    const auto cFreeForFirst = [&] {
        cFirstTrades();
        party.Until([&] { return first.InventoryOpen == first.CopiesOf(kLydia)[0]; }, "the follower is free: the first guest's trade opens");
    };
    auto& dialogue = party.Guest(1).ctx().at<FakeDialogue&>();
    auto& service = party.Guest(1).ctx().at<DialogueService>();
    // The second guest says goodbye: the host hears it after that guest's menu closed (one connection, in order).
    const auto cSecondSaysGoodbye = [&] {
        party.Until([&] { return dialogue.MenuOpen && dialogue.ListShown && dialogue.AllowProgress && service.Joined(); },
                    "the second guest is back in the conversation and can pick");
        party.As(party.Guest(1), [&] { dialogue.PlayerPicks(0); });
        party.Until([&] { return !hostTalk.Said.empty() && hostTalk.Said.back().Topic == cGoodbye.Topic; },
                    "the host hears the second guest's goodbye");
    };
    party.As(party.Guest(1), [&] { dialogue.PlayerTalksTo(cCopy); });
    party.Until([&] { return dialogue.MenuOpen && dialogue.Options.size() == 2 && service.Joined(); },
                "the inventory picker starts in follower dialogue");

    WHEN("the second guest picks the trade line, trades and closes the menu")
    {
        party.As(party.Guest(1), [&] { dialogue.PlayerPicks(0); });
        party.Until([&] { return second.InventoryOpen == cCopy; }, "the trade line opens the follower's inventory on its picker's game");
        CHECK_FALSE(dialogue.MenuOpen);
        CHECK(service.InConversation()); // the conversation stays, its menu closed
        CHECK(first.InventoryOpen == 0);
        CHECK(host.InventoryOpen == 0);
        CHECK(host.FollowerTargets[0].Character == cFirst);
        // The trade menu's take: a guest's container transfer goes to the host (TESObjectREFR's hook, ContainerTransfers).
        party.As(party.Guest(1), [&] {
            Inventory::Entry pick;
            pick.BaseId = GameId(0, kPick);
            pick.Count = 1;
            REQUIRE(ContainerTransfers::Propose(party.Guest(1), cCopy, FakeEngine::kPlayer, pick));
        });
        party.Until([&] { return host.CountOf(npc, kPick) == 2; }, "the host's follower loses the traded item once");
        CHECK(second.CountOf(FakeEngine::kPlayer, kPick) == 1);
        CHECK(first.CountOf(FakeEngine::kPlayer, kPick) == 0);
        CHECK(host.CountOf(FakeEngine::kPlayer, kPick) == 0);
        cInUseForFirst();
        party.As(party.Guest(1), [&] {
            second.InventoryOpen = 0;
            party.Guest(1).GetRunner().Trigger(MenuEvent{"ContainerMenu", false});
        });
        cSecondSaysGoodbye();
        cFreeForFirst();
        party.As(party.Host(), [&] { host.FollowerOrders.push_back({npc, cSecond, Followers::Command::Follow}); });
        party.Until([&] { return host.FollowerTargets[0].Character == cSecond; },
                    "a new Follow command switches the physical anchor");
        party.Agree("the party agrees on the follower and personal inventory after trading");
    }

    WHEN("the second guest's inventory never opens")
    {
        second.InventoryOpen = 0xFF000999; // its UI already shows a container menu: ContainerMenu::OpenMenu opens none
        party.As(party.Guest(1), [&] { dialogue.PlayerPicks(0); });
        party.Until([&] { return !dialogue.MenuOpen && service.InConversation(); }, "the trade line closes the picker's dialogue menu");
        cInUseForFirst();
        party.Until([&] { return dialogue.MenuOpen; }, "the picker gives up on its inventory and returns to the conversation");
        CHECK(second.InventoryOpen == 0xFF000999);
        cSecondSaysGoodbye();
        cFreeForFirst();
    }

    WHEN("the second guest leaves while trading")
    {
        party.As(party.Guest(1), [&] { dialogue.PlayerPicks(0); });
        party.Until([&] { return second.InventoryOpen == cCopy; }, "the trade line opens the follower's inventory on its picker's game");
        cInUseForFirst();
        party.Leave(party.Guest(1));
        party.Until([&] { return std::ranges::count_if(host.CopiesOf(), [&](uint32_t aId) { return host.Actors.at(aId).Player; }) == 1; },
                    "the host drops the second guest's character, after its trade");
        cFreeForFirst();
    }
}

SCENARIO("A guest activates a follower copy and its owner's actor receives that activation once", "[followers][actors]")
{
    Party party(2, SmokeWorld);
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    auto& other = Party::Engine(party.Guest(1));
    uint32_t npc{};
    party.As(party.Host(), [&] { npc = host.LoadNpc(0x109487, kCell); });
    party.Until([&] { return guest.CopiesOf(0x109487).size() == 1 && other.CopiesOf(0x109487).size() == 1; },
                "both guests see the host's dog");
    party.As(party.Guest(), [&] { guest.Activates(FakeEngine::kPlayer, guest.CopiesOf(0x109487)[0]); });
    party.Until([&] { return !host.Activations.empty(); }, "the host's dog receives the guest's activation");
    CHECK(host.Activations.size() == 1);
    CHECK(host.Activations[0].first == npc);
    CHECK(other.Activations.empty());
}

SCENARIO_METHOD(PartyOfTwo<>, "A saved temporary NPC discovered after a guest connects does not become a second follower",
         "[followers][actors]")
{
    uint32_t npc{};
    party.As(party.Host(), [&] { npc = host.LoadNpc(kLydia, kCell); });
    party.Until([&] { return guest.CopiesOf(kLydia).size() == 1; }, "the guest sees its follower copy");
    uint32_t saved{};
    party.As(party.Guest(), [&] { saved = guest.LoadNpc(kLydia, kCell); });
    party.Until([&] { return !guest.Actors.contains(saved); }, "late discovery discards the guest's unowned saved NPC");
    CHECK(host.Actors.contains(npc));
    CHECK(guest.CopiesOf(kLydia).size() == 1);
    party.Agree("the guest has only the host's follower copy");
}

// follower-anchor-dies, -disconnect: a follower whose guest anchor is down or gone follows the standing host, and its
// guest again once it stands (respawned) or rejoins as a new copy (HostFollowers, Followers::Anchors).
SCENARIO("A guest-anchored follower falls back to the host while its guest is down or away, then returns to it", "[followers][death][join]")
{
    const bool cDies = GENERATE(true, false);
    INFO((cDies ? "the guest dies" : "the guest leaves"));
    Party party(1, SmokeWorld);
    party.Agree("both players are present");
    auto& host = Party::Engine(party.Host());
    auto& guest = Party::Engine(party.Guest());
    const uint32_t cHosts = Character(party, party.Host());
    const uint32_t cGuests = Character(party, party.Guest());
    uint32_t npc{};
    party.As(party.Host(), [&] {
        npc = host.LoadNpc(kLydia, kCell);
        host.PartyFollowers.push_back({npc});
        host.FollowerOrders.push_back({npc, cGuests, Followers::Command::Recruit});
    });
    const auto cFollows = [&](uint32_t aCharacter, const char* acpStep) {
        party.Until([&] { return !host.FollowerTargets.empty() && host.FollowerTargets[0].Character == aCharacter; }, acpStep,
                    [&] { return std::format("follows {:X}", host.FollowerTargets.empty() ? 0 : host.FollowerTargets[0].Character); });
    };
    cFollows(cGuests, "the follower follows the guest that recruited it");

    if (cDies)
    {
        party.As(party.Guest(), [&] { guest.Hit(FakeEngine::kPlayer, 200.f); });
        cFollows(cHosts, "its guest down, it follows the standing host");
        party.Until([&] { return !guest.IsActorDead(FakeEngine::kPlayer) && !party.Guest().ctx().at<DeathService>().IsDown(); },
                    "the guest respawns beside the standing party", {}, nullptr, std::chrono::seconds{30});
        cFollows(cGuests, "its guest standing again, it follows it");
    }
    else
    {
        party.Leave(party.Guest());
        cFollows(cHosts, "its guest away, it follows the host");
        party.Join(party.Guest());
        party.Agree("the guest is back");
        cFollows(Character(party, party.Guest()), "it follows the returning guest's new copy");
    }
}
