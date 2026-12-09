#include "session.h"
#include <Structs/DialogueMessages.h>
#include <Structs/ScriptMessages.h>
#include <Structs/SessionMessages.h>

namespace
{
using namespace HostAuthorityTest;

// The host's game asks for a line's menu on aNpc for aPicker's character (PartyNatives: CallTo::kPicker).
RoutedCallRequest TradeWith(const Session& acSession, uint32_t aNpc, ConnectionId_t aPicker)
{
    RoutedCallRequest call;
    call.To = CallTo::kPicker;
    call.SessionId = acSession.CharacterId(aPicker);
    call.Call = {
        .Class = "Actor", .Function = "OpenInventory", .Self = ScriptForm{.SessionId = aNpc}, .Arguments = {true}};
    return call;
}

PickerMenuClosedRequest Closed(uint32_t aNpc)
{
    PickerMenuClosedRequest closed;
    closed.Reference = ScriptForm{.SessionId = aNpc};
    return closed;
}

// Every player's character is in the host's world (its owner known).
void Arrive(Session& aSession)
{
    for (const ConnectionId_t cPlayer : {kHost, kPeer, kOtherPeer})
    {
        AnnounceCharacterRequest body;
        body.SessionId = aSession.CharacterId(cPlayer);
        body.ReferenceId = GameId(0, 0x14);
        body.CellId = GameId(0, 0x31D2E);
        aSession.Receive(cPlayer, body);
    }
    aSession.Outbox.clear();
}

bool Opened(const Session& aSession, ConnectionId_t aPicker)
{
    const auto cCalls = aSession.SentTo<NotifyRoutedCall>(aPicker);
    return cCalls.size() == 1 && cCalls[0]->To == CallTo::kPicker && cCalls[0]->Call.Function == "OpenInventory";
}
} // namespace

TEST_CASE("PickerMenus: a line's menu goes only to its picker, one player per reference",
          "[HostAuthority][picker-menus]")
{
    Session session;
    Arrive(session);
    const uint32_t cNpc = session.Character(kHost);
    session.Receive(kHost, TradeWith(session, cNpc, kPeer));
    CHECK(Opened(session, kPeer));
    CHECK(session.SentTo<NotifyRoutedCall>(kHost).empty());
    CHECK(session.SentTo<NotifyRoutedCall>(kOtherPeer).empty());

    session.Outbox.clear();
    session.Receive(kHost, TradeWith(session, cNpc, kOtherPeer));
    CHECK(session.SentTo<NotifyRoutedCall>(kOtherPeer).empty());
    REQUIRE(session.SentTo<NotifyChatMessageBroadcast>(kOtherPeer).size() == 1);

    // Another NPC is free.
    const uint32_t cOther = session.Character(kHost);
    session.Receive(kHost, TradeWith(session, cOther, kOtherPeer));
    CHECK(Opened(session, kOtherPeer));
}

TEST_CASE("PickerMenus: the host's own player goes through the same rule", "[HostAuthority][picker-menus]")
{
    Session session;
    Arrive(session);
    const uint32_t cNpc = session.Character(kHost);
    session.Receive(kHost, TradeWith(session, cNpc, kHost));
    CHECK(Opened(session, kHost));
    session.Outbox.clear();
    session.Receive(kHost, TradeWith(session, cNpc, kPeer));
    CHECK(session.SentTo<NotifyRoutedCall>(kPeer).empty());
    CHECK(session.SentTo<NotifyChatMessageBroadcast>(kPeer).size() == 1);
}

TEST_CASE("PickerMenus: only the host's game asks for a menu", "[HostAuthority][picker-menus]")
{
    Session session;
    Arrive(session);
    const uint32_t cNpc = session.Character(kHost);
    session.Receive(kPeer, TradeWith(session, cNpc, kOtherPeer));
    CHECK(session.SentTo<NotifyRoutedCall>(kOtherPeer).empty());
    CHECK(session.SentTo<NotifyRoutedCall>(kPeer).empty());
}

TEST_CASE("PickerMenus: a reference is freed by its menu's close, its player leaving, or itself leaving",
          "[HostAuthority][picker-menus]")
{
    Session session;
    Arrive(session);
    const uint32_t cNpc = session.Character(kHost);
    session.Receive(kHost, TradeWith(session, cNpc, kPeer));
    REQUIRE(Opened(session, kPeer));
    session.Outbox.clear();

    SECTION("the picker's game says it closed (or never opened); no other game can say so")
    {
        session.Receive(kOtherPeer, Closed(cNpc));
        session.Receive(kHost, TradeWith(session, cNpc, kOtherPeer));
        CHECK(session.SentTo<NotifyRoutedCall>(kOtherPeer).empty());
        session.Receive(kPeer, Closed(cNpc));
    }
    SECTION("the picker leaves")
    {
        session.Leave(kPeer);
    }
    SECTION("the reference leaves the session")
    {
        RequestRemoveCharacter removal;
        removal.SessionId = cNpc;
        session.Receive(kHost, removal);
    }
    session.Outbox.clear();
    session.Receive(kHost, TradeWith(session, cNpc, kOtherPeer));
    CHECK(Opened(session, kOtherPeer));
}
