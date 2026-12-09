// The map and chat: a player's waypoint and chat lines.
#include "session.h"
#include <ChatMessageTypes.h>

TEST_CASE("Waypoints: a player's reaches everyone else", "[HostAuthority][Chat]")
{
    Session session;

    SetWaypointRequest set;
    set.Position = glm::vec3(100.f, 200.f, 300.f);
    set.WorldSpaceFormID = GameId(0, 0x3C);
    session.Receive(kPeer, set);
    for (const auto cTo : {kHost, kOtherPeer})
    {
        const auto cNotifies = session.SentTo<NotifySetWaypoint>(cTo);
        REQUIRE(cNotifies.size() == 1);
        CHECK(cNotifies[0]->Position == set.Position);
        CHECK(cNotifies[0]->WorldSpaceFormID == set.WorldSpaceFormID);
    }
    CHECK(session.SentTo<NotifySetWaypoint>(kPeer).empty());

    session.Receive(kPeer, RemoveWaypointRequest{});
    CHECK(session.SentTo<NotifyRemoveWaypoint>(kHost).size() == 1);
    CHECK(session.SentTo<NotifyRemoveWaypoint>(kPeer).empty());
}

TEST_CASE("Chat: to everyone, the sender too, under its name and as typed", "[HostAuthority][Chat]")
{
    Session session;

    SendChatMessageRequest chat;
    chat.ChatMessage = "<b>hello</b> there";
    session.Receive(kPeer, chat);
    for (const auto cTo : {kHost, kPeer, kOtherPeer})
    {
        const auto cNotifies = session.SentTo<NotifyChatMessageBroadcast>(cTo);
        REQUIRE(cNotifies.size() == 1);
        CHECK(cNotifies[0]->MessageType == kPlayerChat);
        CHECK(cNotifies[0]->PlayerName == "Lydia");
        CHECK(cNotifies[0]->ChatMessage == "<b>hello</b> there");
    }
}

TEST_CASE("Chat: player text cannot become a system line", "[HostAuthority][Chat]")
{
    Session session;

    SendChatMessageRequest chat;
    chat.ChatMessage = "The session is ending";
    session.Receive(kPeer, chat);
    for (const auto cTo : {kHost, kPeer, kOtherPeer})
    {
        const auto cLines = session.SentTo<NotifyChatMessageBroadcast>(cTo);
        REQUIRE(cLines.size() == 1);
        CHECK(cLines[0]->MessageType == kPlayerChat);
        CHECK(cLines[0]->PlayerName == "Lydia");
        CHECK(cLines[0]->ChatMessage == chat.ChatMessage);
    }
}

TEST_CASE("Chat: a line is cut to the chat's length, whole characters, without control characters", "[HostAuthority][Chat]")
{
    // The chat box shows markup as text: it stays.
    CHECK(ChatText("1 < 2 and <3 >_>") == "1 < 2 and <3 >_>");
    CHECK(ChatText("one\ntwo\tthree\x7f") == "onetwothree");

    const std::string cLong(kChatMaxLength + 10, 'a');
    CHECK(ChatText(cLong).size() == kChatMaxLength);
    // An é ("\xc3\xa9") across the limit is left out, not cut in half.
    const std::string cAcross = std::string(kChatMaxLength - 1, 'a') + "\xc3\xa9";
    CHECK(ChatText(cAcross) == std::string(kChatMaxLength - 1, 'a'));
    const std::string cFits = std::string(kChatMaxLength - 2, 'a') + "\xc3\xa9";
    CHECK(ChatText(cFits) == cFits);
}

TEST_CASE("Bug report: one report, named once, to every game with who typed it", "[HostAuthority][Chat]")
{
    Session session;

    BugReportRequest report;
    report.Text = "the bandit froze";
    session.Receive(kPeer, report);
    std::string id;
    for (const auto cTo : {kHost, kPeer, kOtherPeer})
    {
        const auto cNotifies = session.SentTo<NotifyBugReport>(cTo);
        REQUIRE(cNotifies.size() == 1);
        CHECK(cNotifies[0]->Text == "the bandit froze");
        CHECK(cNotifies[0]->By == "Lydia");
        CHECK_FALSE(cNotifies[0]->Id.empty());
        if (id.empty())
            id = cNotifies[0]->Id;
        CHECK(cNotifies[0]->Id == id);
    }
}

TEST_CASE("A renamed player's name reaches everyone and its later chat lines", "[HostAuthority][Chat]")
{
    // The party's lists follow the name part of the player's character (one-simulator.md, piece 2).
    Session session;
    const uint32_t cCharacter = session.Character(kPeer);

    RecordRequest renamed;
    renamed.Id = cCharacter;
    renamed.Part = {RecordKind::kName, 1, "Rinara"};
    session.Receive(kPeer, renamed);
    for (const auto cTo : {kHost, kOtherPeer})
    {
        const auto cNotifies = session.SentTo<NotifyPlayerName>(cTo);
        REQUIRE(cNotifies.size() == 1);
        CHECK(cNotifies[0]->Name == "Rinara");
    }
    CHECK(session.SentTo<NotifyPlayerName>(kPeer).empty());

    SendChatMessageRequest line;
    line.ChatMessage = "hello";
    session.Receive(kPeer, line);
    const auto cLines = session.SentTo<NotifyChatMessageBroadcast>(kHost);
    REQUIRE(cLines.size() == 1);
    CHECK(cLines[0]->PlayerName == "Rinara");

    renamed.Part = {RecordKind::kName, 2, "\x01"};
    session.Receive(kPeer, renamed);
    CHECK(session.SentTo<NotifyPlayerName>(kHost).size() == 1); // a name of nothing printable is refused

    // An NPC's name is no player's.
    const uint32_t cNpc = session.Character(kHost);
    renamed.Id = cNpc;
    renamed.Part = {RecordKind::kName, 1, "Lydia"};
    session.Receive(kHost, renamed);
    CHECK(session.SentTo<NotifyPlayerName>(kPeer).empty());
}

TEST_CASE("The host's game names an actor another game owns: its owner alone is told", "[HostAuthority][Chat]")
{
    Session session;
    const uint32_t cPeerHorse = session.Character(kPeer);
    const uint32_t cHostNpc = session.Character(kHost);

    session.Authority().NameActor(cPeerHorse, "Petra");
    const auto cNotifies = session.SentTo<NotifyActorName>(kPeer);
    REQUIRE(cNotifies.size() == 1);
    CHECK(cNotifies[0]->ActorId == cPeerHorse);
    CHECK(cNotifies[0]->Name == "Petra");
    CHECK(session.SentTo<NotifyActorName>(kOtherPeer).empty()); // its owner's name part reaches it
    CHECK(session.SentTo<NotifyActorName>(kHost).empty());

    session.Outbox.clear();
    session.Authority().NameActor(cHostNpc, "Petra"); // the host's own: its name part says it
    CHECK(session.Outbox.empty());
}
