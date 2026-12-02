// The party's income (inventory-changes.md, "Gold"): gold a player gains every other player gains; a spend is only its
// spender's.
#include "session.h"

#include <items/HostPartyItems.h>

#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/RequestInventoryChanges.h>

namespace
{
// Every player's character announced, the host's own too; its session id by owner.
std::map<ConnectionId_t, uint32_t> Players(Session& aSession)
{
    std::map<ConnectionId_t, uint32_t> characters;
    for (const ConnectionId_t cPlayer : {kHost, kPeer, kOtherPeer})
    {
        AnnounceCharacterRequest announce;
        announce.SessionId = aSession.CharacterId(cPlayer);
        announce.ReferenceId = GameId(0, 0x14);
        aSession.Receive(cPlayer, announce);
        characters[cPlayer] = announce.SessionId;
    }
    aSession.Outbox.clear();
    return characters;
}

RequestInventoryChanges Gold(uint32_t aCharacter, int32_t aCount)
{
    RequestInventoryChanges change;
    change.SessionId = aCharacter;
    change.Item.BaseId = Payloads::PartyGold::kGold;
    change.Item.Count = aCount;
    change.UpdateClients = true;
    return change;
}

// What each game was told to add, in order.
std::vector<int32_t> Added(Session& aSession, ConnectionId_t aGame)
{
    std::vector<int32_t> added;
    for (const auto* cpSent : aSession.SentTo<NotifyPartyGold>(aGame))
        added.push_back(cpSent->Added);
    return added;
}
} // namespace

TEST_CASE("A guest's income is every player's; its own game has it already", "[HostAuthority][Purse]")
{
    Session session;
    const auto cPlayers = Players(session);

    session.Receive(kPeer, Gold(cPlayers.at(kPeer), 50));
    CHECK(Added(session, kPeer).empty());
    CHECK(Added(session, kHost) == std::vector{50});
    CHECK(Added(session, kOtherPeer) == std::vector{50});
    CHECK(session.SentTo<NotifyInventoryChanges>(kHost).empty()); // not relayed as an item
}

TEST_CASE("A guest's own gold change reaches the host's copy of it at once (a fine judged on it next)", "[HostAuthority][Purse]")
{
    Session session;
    const auto cPlayers = Players(session);
    session.Receive(kPeer, Gold(cPlayers.at(kPeer), 50));
    session.Receive(kPeer, Gold(cPlayers.at(kPeer), -20));
    CHECK(session.CopyGold[cPlayers.at(kPeer)] == 30);
    CHECK_FALSE(session.CopyGold.contains(cPlayers.at(kOtherPeer)));

    session.Receive(kHost, Gold(cPlayers.at(kPeer), 25)); // the host's script changed its copy itself
    CHECK(session.CopyGold[cPlayers.at(kPeer)] == 30);
}

TEST_CASE("The host's player's income is every guest's", "[HostAuthority][Purse]")
{
    Session session;
    const auto cPlayers = Players(session);
    session.Receive(kHost, Gold(cPlayers.at(kHost), 30));
    CHECK(Added(session, kHost).empty());
    CHECK(Added(session, kPeer) == std::vector{30});
    CHECK(Added(session, kOtherPeer) == std::vector{30});
}

TEST_CASE("A spend is only its spender's: no other game is told to pay", "[HostAuthority][Purse]")
{
    Session session;
    const auto cPlayers = Players(session);
    session.Receive(kPeer, Gold(cPlayers.at(kPeer), -40)); // training, a purchase: the guest's own game paid
    session.Receive(kHost, Gold(cPlayers.at(kHost), -25));
    for (const ConnectionId_t cGame : {kHost, kPeer, kOtherPeer})
        CHECK(Added(session, cGame).empty());
}

TEST_CASE("The host's script on a guest's copy: income reaches every player, a spend only that guest", "[HostAuthority][Purse]")
{
    Session session;
    const auto cPlayers = Players(session);

    session.Receive(kHost, Gold(cPlayers.at(kPeer), 25)); // a quest reward on the guest's copy (rule 2)
    for (const ConnectionId_t cGame : {kHost, kPeer, kOtherPeer})
        CHECK(Added(session, cGame) == std::vector{25});

    session.Outbox.clear();
    session.Receive(kHost, Gold(cPlayers.at(kPeer), -10)); // the host's script takes gold from the guest's copy
    CHECK(Added(session, kPeer) == std::vector{-10});
    CHECK(Added(session, kHost).empty());
    CHECK(Added(session, kOtherPeer).empty());
}

TEST_CASE("A guest cannot change another player's gold, and an NPC's gold is an item", "[HostAuthority][Purse]")
{
    Session session;
    const auto cPlayers = Players(session);
    session.Receive(kPeer, Gold(cPlayers.at(kOtherPeer), 1000));
    for (const ConnectionId_t cGame : {kHost, kPeer, kOtherPeer})
        CHECK(Added(session, cGame).empty());

    const uint32_t cNpc = session.Character(kHost);
    session.Receive(kHost, Gold(cNpc, 10));
    CHECK(Added(session, kPeer).empty());
    CHECK(session.SentTo<NotifyInventoryChanges>(kPeer).empty()); // its items part carries it (one-simulator.md piece 3)
}

TEST_CASE("A guest entering keeps its own gold: no purse is sent", "[HostAuthority][Purse]")
{
    Session session;
    AnnounceCharacterRequest announce;
    announce.SessionId = session.CharacterId(kHost);
    announce.ReferenceId = GameId(0, 0x14);
    session.Receive(kHost, announce);
    announce.SessionId = session.CharacterId(kPeer);
    session.Receive(kPeer, announce);
    CHECK(Added(session, kPeer).empty());
    CHECK(Added(session, kHost).empty());
}

TEST_CASE("A player's spending is told in every game's chat; a gain is not", "[HostAuthority][Purse]")
{
    Session session;
    const auto cPlayers = Players(session);

    session.Receive(kPeer, Gold(cPlayers.at(kPeer), -40));
    for (const ConnectionId_t cGame : {kHost, kPeer, kOtherPeer})
    {
        const auto cLines = session.SentTo<NotifyChatMessageBroadcast>(cGame);
        REQUIRE(cLines.size() == 1);
        CHECK(cLines[0]->MessageType == kSystemMessage);
        const std::string& cText = cLines[0]->ChatMessage;
        CHECK(cText.starts_with("Lydia "));
        CHECK(cText.ends_with(" 40 gold"));
        CHECK(std::ranges::any_of(HostPartyItems::cSpendWords, [&](std::string_view aWord) { return cText == std::format("Lydia {} 40 gold", aWord); }));
    }

    SECTION("the host's own spending names the host's player")
    {
        session.Outbox.clear();
        session.Receive(kHost, Gold(cPlayers.at(kHost), -5));
        const auto cLines = session.SentTo<NotifyChatMessageBroadcast>(kPeer);
        REQUIRE(cLines.size() == 1);
        CHECK(cLines[0]->ChatMessage.starts_with("Dovahkiin "));
    }
    SECTION("gold gained says nothing")
    {
        session.Outbox.clear();
        session.Receive(kPeer, Gold(cPlayers.at(kPeer), 10));
        CHECK(session.SentTo<NotifyChatMessageBroadcast>(kPeer).empty());
    }
}
