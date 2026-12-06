// Party items (inventory-changes.md, "Party items"): the host's player's party stacks (quest items) are the party's
// counts; any player's change of one changes them, and every game hears the count now. A key or the story's gift is
// copied: every other player gets its own (NotifyItemGift).
#include "session.h"

#include <items/PartyItems.h>

#include <Messages/ContainerTransferRequest.h>
#include <Messages/NotifyChatMessageBroadcast.h>
#include <Messages/NotifyInventoryChanges.h>
#include <Messages/RequestInventoryChanges.h>

namespace
{
const GameId kSword{0, 0x12EB7};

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

RequestInventoryChanges Sword(uint32_t aCharacter, int32_t aCount, bool aNew = false, const char* acpName = "[Q] Iron Sword")
{
    RequestInventoryChanges change;
    change.SessionId = aCharacter;
    change.Item.BaseId = kSword;
    change.Item.Count = aCount;
    change.Item.ExtraName = acpName;
    change.NewPartyItem = aNew;
    return change;
}

const NotifyPartyItem* Heard(Session& aSession, ConnectionId_t aGame)
{
    const auto cSent = aSession.SentTo<NotifyPartyItem>(aGame);
    return cSent.empty() ? nullptr : cSent.back();
}

const NotifyItemGift* Gifted(Session& aSession, ConnectionId_t aGame)
{
    const auto cSent = aSession.SentTo<NotifyItemGift>(aGame);
    return cSent.empty() ? nullptr : cSent.back();
}
} // namespace

TEST_CASE("A guest's new party item is the party's: the host's player carries it and every game hears it", "[HostAuthority][PartyItems]")
{
    Session session;
    const auto cPlayers = Players(session);

    session.Receive(kPeer, Sword(cPlayers.at(kPeer), 1, true));
    CHECK(session.PartyItems[{kSword, "[Q] Iron Sword"}] == 1);
    for (const ConnectionId_t cGame : {kHost, kPeer, kOtherPeer})
    {
        REQUIRE(Heard(session, cGame));
        CHECK(Heard(session, cGame)->Item.Count == 1);
        CHECK(Heard(session, cGame)->Item.ExtraName == "[Q] Iron Sword");
    }
    CHECK(Heard(session, kPeer)->Shown == 0);
    CHECK(Heard(session, kOtherPeer)->Shown == 1);
    CHECK(session.SentTo<NotifyInventoryChanges>(kHost).empty()); // not relayed as an item
    const auto cLines = session.SentTo<NotifyChatMessageBroadcast>(kOtherPeer);
    REQUIRE(cLines.size() == 1);
    CHECK(cLines[0]->ChatMessage == "Lydia found Iron Sword for the party");

    SECTION("dropping it takes it from everyone, and says nothing")
    {
        session.Outbox.clear();
        session.Receive(kPeer, Sword(cPlayers.at(kPeer), -1));
        CHECK(session.PartyItems[{kSword, "[Q] Iron Sword"}] == 0);
        CHECK(Heard(session, kHost)->Item.Count == 0);
        CHECK(session.SentTo<NotifyChatMessageBroadcast>(kHost).empty());
    }
}

TEST_CASE("The host's own change of a party stack is in its inventory already", "[HostAuthority][PartyItems]")
{
    Session session;
    const auto cPlayers = Players(session);
    session.PartyItems[{kSword, "[Q] Iron Sword"}] = 1; // the host's player dropped 1 of 2: its engine already took it

    session.Receive(kHost, Sword(cPlayers.at(kHost), -1));
    CHECK(session.PartyItems[{kSword, "[Q] Iron Sword"}] == 1);
    CHECK(Heard(session, kPeer)->Item.Count == 1);
}

TEST_CASE("The story's gift to the host's player is copied to every other player, told as received", "[HostAuthority][PartyItems]")
{
    Session session;
    const auto cPlayers = Players(session);
    auto gift = Sword(cPlayers.at(kHost), 3, false, "");
    gift.StoryGiven = true;
    session.Receive(kHost, gift);
    CHECK(session.PartyItems[{kSword, "[Q] Iron Sword"}] == 0); // no party item
    CHECK_FALSE(Gifted(session, kHost));                     // its own engine added it
    for (const ConnectionId_t cGame : {kPeer, kOtherPeer})
    {
        REQUIRE(Gifted(session, cGame));
        CHECK(Gifted(session, cGame)->Item.Count == 3);
        CHECK_FALSE(Gifted(session, cGame)->TopUp);
        CHECK_FALSE(Gifted(session, cGame)->Wear);
    }
    CHECK(session.SentTo<NotifyChatMessageBroadcast>(kPeer).at(0)->ChatMessage == "The party received Iron Sword");

    SECTION("the story dressing the host's player: every other player wears its copy")
    {
        session.Outbox.clear();
        gift.Wear = true;
        session.Receive(kHost, gift);
        CHECK(Gifted(session, kPeer)->Wear);
        CHECK(Gifted(session, kOtherPeer)->Wear);
    }
}

TEST_CASE("The host's script's gift on a guest's character: that guest's game gets the item, the others a copy", "[HostAuthority][PartyItems]")
{
    Session session;
    const auto cPlayers = Players(session);
    auto gift = Sword(cPlayers.at(kPeer), 1, false, "");
    gift.StoryGiven = gift.UpdateClients = true;
    session.Receive(kHost, gift);
    CHECK_FALSE(Gifted(session, kPeer));
    CHECK(Gifted(session, kHost));
    CHECK(Gifted(session, kOtherPeer));
    REQUIRE(session.SentTo<NotifyInventoryChanges>(kPeer).size() == 1); // its owner runs the change
    CHECK(session.SentTo<NotifyInventoryChanges>(kPeer)[0]->Item.Count == 1);
    CHECK_FALSE(session.SentTo<NotifyInventoryChanges>(kPeer)[0]->Item.ExtraWorn);

    SECTION("the story dressing that guest's character: it wears it, and every other player its copy")
    {
        session.Outbox.clear();
        gift.Wear = true;
        session.Receive(kHost, gift);
        REQUIRE(session.SentTo<NotifyInventoryChanges>(kPeer).size() == 1);
        CHECK(session.SentTo<NotifyInventoryChanges>(kPeer)[0]->Item.ExtraWorn);
        CHECK(Gifted(session, kHost)->Wear);
        CHECK(Gifted(session, kOtherPeer)->Wear);
    }
}

TEST_CASE("A guest cannot change another player's party items; loot is no party item", "[HostAuthority][PartyItems]")
{
    Session session;
    const auto cPlayers = Players(session);
    session.Receive(kPeer, Sword(cPlayers.at(kOtherPeer), 1, true));
    CHECK(session.PartyItems[{kSword, "[Q] Iron Sword"}] == 0);
    CHECK(session.SentTo<NotifyPartyItem>(kHost).empty());

    session.Receive(kPeer, Sword(cPlayers.at(kPeer), 1, false, ""));
    CHECK(session.SentTo<NotifyPartyItem>(kHost).empty());
}

TEST_CASE("A guest entering hears the party's whole list of items, on every game", "[HostAuthority][PartyItems]")
{
    Session session;
    session.PartyItems[{kSword, "[Q] Iron Sword"}] = 2;
    session.PartyItems[{GameId(0, 0x93B08), "[Q] Key to Breezehome"}] = 0; // the party had it and dropped it
    for (const ConnectionId_t cPlayer : {kHost, kOtherPeer, kPeer}) // kPeer enters last
    {
        session.Outbox.clear();
        AnnounceCharacterRequest announce;
        announce.SessionId = session.CharacterId(cPlayer);
        announce.ReferenceId = GameId(0, 0x14);
        session.Receive(cPlayer, announce);
    }

    for (const ConnectionId_t cGame : {kHost, kPeer, kOtherPeer})
    {
        const auto cSent = session.SentTo<NotifyPartyItems>(cGame);
        REQUIRE(cSent.size() == 1);
        REQUIRE(cSent.back()->Items.size() == 1);
        CHECK(cSent.back()->Items[0].BaseId == kSword);
        CHECK(cSent.back()->Items[0].Count == 2);
    }
}

TEST_CASE("A guest's take of a party stack from a host chest is the party's", "[HostAuthority][PartyItems]")
{
    Session session;
    const auto cPlayers = Players(session);
    ContainerTransferRequest take;
    take.Container = GameId(0, 0xC2CE8);
    take.Item = Sword(cPlayers.at(kPeer), 1).Item;
    session.Receive(kPeer, take);
    CHECK(session.PartyItems[{kSword, "[Q] Iron Sword"}] == 1); // the host's player carries it
    REQUIRE(Heard(session, kOtherPeer));
    CHECK(Heard(session, kOtherPeer)->Item.Count == 1);
    CHECK(Heard(session, kOtherPeer)->Shown == 1);
    REQUIRE(Heard(session, kPeer));
    CHECK(Heard(session, kPeer)->Shown == 0); // its engine showed its own take

    SECTION("and storing it again is the party's too")
    {
        take.Item.Count = -1;
        session.Receive(kPeer, take);
        CHECK(session.PartyItems[{kSword, "[Q] Iron Sword"}] == 0);
        CHECK(Heard(session, kOtherPeer)->Item.Count == 0);
    }
}

TEST_CASE("A guest's take of a quest alias's item the host's player got sends no grant; chat names the guest", "[HostAuthority][PartyItems]")
{
    // HostEngine::MoveAliasStack moved the Golden Claw to the host's player with its alias: its arrival there is the
    // party's (InventoryService); the guest gets its copy as a party item, not a grant of its own.
    Session session;
    const auto cPlayers = Players(session);
    const GameId cClaw(0, 0x39647);
    // The host's player's arrival reaches the party's items inside the move (the host's local route).
    session.Transferred = [&](const ContainerTransferRequest& acRequest) {
        Inventory::Entry moved = acRequest.Item;
        moved.IsQuestItem = true;
        RequestInventoryChanges arrival;
        arrival.SessionId = cPlayers.at(kHost);
        arrival.Item = moved;
        arrival.NewPartyItem = true;
        session.Receive(kHost, arrival);
        return moved;
    };
    ContainerTransferRequest take;
    take.Container = GameId(0, 0xC2CE8);
    take.Item.BaseId = cClaw;
    take.Item.Count = 1;
    session.Receive(kPeer, take);
    CHECK(session.SentTo<NotifyInventoryChanges>(kPeer).empty());
    const auto cLines = session.SentTo<NotifyChatMessageBroadcast>(kOtherPeer);
    REQUIRE(cLines.size() == 1);
    CHECK(cLines[0]->ChatMessage == "Lydia found Iron Sword for the party"); // the session's ItemName is the sword's
}

TEST_CASE("A guest's key arrival stays its own; every other player gets one if it has none", "[HostAuthority][PartyItems]")
{
    Session session;
    const auto cPlayers = Players(session);
    session.FormTypes[GameId(0, 0x93B08)] = PartyItems::cKeyFormType;
    RequestInventoryChanges found;
    found.SessionId = cPlayers.at(kPeer);
    found.Item.BaseId = GameId(0, 0x93B08);
    found.Item.Count = 1;
    session.Receive(kPeer, found);
    CHECK(session.PartyItems[{GameId(0, 0x93B08), "[Q] Iron Sword"}] == 0); // no party item
    CHECK_FALSE(Heard(session, kPeer));
    CHECK_FALSE(Gifted(session, kPeer));
    for (const ConnectionId_t cGame : {kHost, kOtherPeer})
    {
        REQUIRE(Gifted(session, cGame));
        CHECK(Gifted(session, cGame)->TopUp);
        CHECK(Gifted(session, cGame)->Item.BaseId == GameId(0, 0x93B08));
    }
    CHECK(session.SentTo<NotifyChatMessageBroadcast>(kOtherPeer).at(0)->ChatMessage == "Lydia found Iron Sword for the party");

    SECTION("a guest naming another player's character gives nobody anything")
    {
        session.Outbox.clear();
        RequestInventoryChanges other = found;
        other.SessionId = cPlayers.at(kOtherPeer);
        session.Receive(kPeer, other);
        auto story = Sword(cPlayers.at(kOtherPeer), 1, false, "");
        story.StoryGiven = true;
        session.Receive(kPeer, story);
        for (const ConnectionId_t cGame : {kHost, kPeer, kOtherPeer})
            CHECK_FALSE(Gifted(session, cGame));
        CHECK(session.SentTo<NotifyChatMessageBroadcast>(kHost).empty());
    }
    SECTION("an ordinary item stays the finder's, copied to nobody")
    {
        session.Outbox.clear();
        RequestInventoryChanges loot = found;
        loot.Item.BaseId = GameId(0, 0x12EB7);
        session.Receive(kPeer, loot);
        CHECK_FALSE(Heard(session, kPeer));
        CHECK_FALSE(Gifted(session, kHost));
    }
}

TEST_CASE("A guest sells the party's item: the host's player's real one goes to the merchant", "[HostAuthority][PartyItems]")
{
    Session session;
    const auto cPlayers = Players(session);
    session.PartyItems[{kSword, "[Q] Iron Sword"}] = 1;
    const uint32_t cMerchant = session.Character(kHost);
    std::vector<ContainerTransferRequest> puts;
    session.Transferred = [&](const ContainerTransferRequest& acPut) {
        puts.push_back(acPut);
        session.PartyItems[{kSword, "[Q] Iron Sword"}] += acPut.Item.Count;
        return acPut.Item;
    };
    RequestInventoryChanges sale = Sword(cPlayers.at(kPeer), -1);

    SECTION("to a host's NPC: put there, not deleted")
    {
        sale.MovedWithActor = cMerchant;
        session.Receive(kPeer, sale);
        REQUIRE(puts.size() == 1);
        CHECK(puts[0].ContainerActorId == cMerchant);
        CHECK(puts[0].Item.Count == -1);
        CHECK(session.PartyItems[{kSword, "[Q] Iron Sword"}] == 0);
        REQUIRE(Heard(session, kOtherPeer));
        CHECK(Heard(session, kOtherPeer)->Item.Count == 0);
    }
    SECTION("a host's script moving the guest's copy's mirror: no put, the host's game moved it")
    {
        sale.MovedWithActor = cMerchant;
        session.Receive(kHost, sale);
        CHECK(puts.empty());
    }
    SECTION("the merchant gone: the real stack kept, the seller's mirror back")
    {
        session.Transferred = [&](const ContainerTransferRequest& acPut) {
            puts.push_back(acPut);
            Inventory::Entry none = acPut.Item;
            none.Count = 0;
            return none;
        };
        sale.MovedWithActor = cMerchant;
        session.Receive(kPeer, sale);
        CHECK(puts.size() == 1);
        CHECK(session.PartyItems[{kSword, "[Q] Iron Sword"}] == 1);
        REQUIRE(Heard(session, kPeer));
        CHECK(Heard(session, kPeer)->Item.Count == 1);
    }
    SECTION("to another player: no put, the party's count only")
    {
        sale.MovedWithActor = cPlayers.at(kOtherPeer);
        session.Receive(kPeer, sale);
        CHECK(puts.empty());
        CHECK(session.PartyItems[{kSword, "[Q] Iron Sword"}] == 0);
    }
}

TEST_CASE("A guest buys the party's item back: the host's player takes the real one from the merchant", "[HostAuthority][PartyItems]")
{
    Session session;
    const auto cPlayers = Players(session);
    const uint32_t cMerchant = session.Character(kHost);
    std::vector<ContainerTransferRequest> takes;
    RequestInventoryChanges purchase = Sword(cPlayers.at(kPeer), 1);
    purchase.MovedWithActor = cMerchant;

    SECTION("its alias stack moved to the host's player: no second one made")
    {
        session.Transferred = [&](const ContainerTransferRequest& acTake) {
            takes.push_back(acTake);
            session.PartyItems[{kSword, "[Q] Iron Sword"}] += acTake.Item.Count;
            Inventory::Entry moved = acTake.Item;
            moved.IsQuestItem = true;
            return moved;
        };
        session.Receive(kPeer, purchase);
        REQUIRE(takes.size() == 1);
        CHECK(takes[0].ContainerActorId == cMerchant);
        CHECK(takes[0].Item.Count == 1);
        CHECK(session.PartyItems[{kSword, "[Q] Iron Sword"}] == 1);
        REQUIRE(Heard(session, kOtherPeer));
        CHECK(Heard(session, kOtherPeer)->Item.Count == 1);
    }
    SECTION("taken off the merchant only (no alias): the host's player gets one")
    {
        session.Transferred = [&](const ContainerTransferRequest& acTake) {
            takes.push_back(acTake);
            return acTake.Item;
        };
        session.Receive(kPeer, purchase);
        CHECK(takes.size() == 1);
        CHECK(session.PartyItems[{kSword, "[Q] Iron Sword"}] == 1);
    }
    SECTION("from another player: no take")
    {
        purchase.MovedWithActor = cPlayers.at(kOtherPeer);
        session.Receive(kPeer, purchase);
        CHECK(takes.empty());
        CHECK(session.PartyItems[{kSword, "[Q] Iron Sword"}] == 1);
    }
}
