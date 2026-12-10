// HostBusy: one player at a time with an actor per kind (docs/design/sync-kinds.md).
#include "session.h"

namespace
{
BusyRequest AskBusy(uint32_t aStarter, uint32_t aPartner, uint64_t aTick = 100, uint32_t aDetail = 45,
                    uint8_t aKind = Payloads::Busy::kKillMove)
{
    BusyRequest request;
    request.Kind = aKind;
    request.Starter = aStarter;
    request.Partner = aPartner;
    request.Tick = aTick;
    request.Detail = aDetail;
    return request;
}

BusyEndRequest EndBusy(uint32_t aStarter, uint8_t aKind = Payloads::Busy::kKillMove)
{
    BusyEndRequest request;
    request.Kind = aKind;
    request.Starter = aStarter;
    return request;
}
} // namespace

TEST_CASE("Busy: grant sets both actors and notifies every game; busy pair refused to asker only", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);
    session.Outbox.clear();

    session.Receive(kPeer, AskBusy(cPeerPlayer, cWolf, 250, 77));
    for (const ConnectionId_t cPlayer : {kHost, kPeer, kOtherPeer})
    {
        const auto cSet = session.SentTo<NotifyBusy>(cPlayer);
        REQUIRE(cSet.size() == 1);
        CHECK(cSet[0]->Kind == Payloads::Busy::kKillMove);
        CHECK(cSet[0]->Starter == cPeerPlayer);
        CHECK(cSet[0]->Partner == cWolf);
        CHECK(cSet[0]->Tick == 250);
        CHECK(cSet[0]->Set);
    }
    CHECK(session.SentTo<NotifyBusyRefused>(kPeer).empty());

    // Either actor busy in the same kind: refused to the asker only, carrying Detail as sent.
    session.Outbox.clear();
    session.Receive(kOtherPeer, AskBusy(cOtherPlayer, cWolf, 300, 99));
    const auto cRefused = session.SentTo<NotifyBusyRefused>(kOtherPeer);
    REQUIRE(cRefused.size() == 1);
    CHECK(cRefused[0]->Kind == Payloads::Busy::kKillMove);
    CHECK(cRefused[0]->Starter == cOtherPlayer);
    CHECK(cRefused[0]->Partner == cWolf);
    CHECK(cRefused[0]->Tick == 300);
    CHECK(cRefused[0]->Detail == 99);
    CHECK(cRefused[0]->Why == Payloads::Busy::kBusy);
    CHECK(session.SentTo<NotifyBusyRefused>(kHost).empty());
    CHECK(session.SentTo<NotifyBusyRefused>(kPeer).empty());
    CHECK(session.SentTo<NotifyBusy>(kHost).empty());

    // Asking for the starter as partner is also busy (both actors are set).
    session.Outbox.clear();
    session.Receive(kOtherPeer, AskBusy(cOtherPlayer, cPeerPlayer, 310, 42));
    REQUIRE(session.SentTo<NotifyBusyRefused>(kOtherPeer).size() == 1);
    CHECK(session.SentTo<NotifyBusyRefused>(kOtherPeer)[0]->Why == Payloads::Busy::kBusy);
    CHECK(session.SentTo<NotifyBusyRefused>(kPeer).empty());
}

TEST_CASE("Busy: non-owner and missing partner are refused to the asker only", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Outbox.clear();

    // Asker does not own Starter.
    session.Receive(kOtherPeer, AskBusy(cPeerPlayer, cWolf, 100, 55));
    const auto cNotOwner = session.SentTo<NotifyBusyRefused>(kOtherPeer);
    REQUIRE(cNotOwner.size() == 1);
    CHECK(cNotOwner[0]->Why == Payloads::Busy::kNotOwner);
    CHECK(cNotOwner[0]->Detail == 55);
    CHECK(session.SentTo<NotifyBusyRefused>(kHost).empty());
    CHECK(session.SentTo<NotifyBusyRefused>(kPeer).empty());

    // Partner does not exist: kCannotPair to asker only.
    session.Outbox.clear();
    session.Receive(kPeer, AskBusy(cPeerPlayer, 999999, 120, 66));
    const auto cMissing = session.SentTo<NotifyBusyRefused>(kPeer);
    REQUIRE(cMissing.size() == 1);
    CHECK(cMissing[0]->Why == Payloads::Busy::kCannotPair);
    CHECK(cMissing[0]->Detail == 66);
    CHECK(session.SentTo<NotifyBusyRefused>(kHost).empty());
}

TEST_CASE("Busy: only the starter's owner may end it", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Receive(kPeer, AskBusy(cPeerPlayer, cWolf, 250));
    session.Outbox.clear();

    // Host (owns victim) and another peer cannot end peer's busy entry.
    session.Receive(kHost, EndBusy(cPeerPlayer));
    session.Receive(kOtherPeer, EndBusy(cPeerPlayer));
    session.Receive(kHost, EndBusy(cWolf));
    CHECK(session.SentTo<NotifyBusy>(kHost).empty());
    CHECK(session.SentTo<NotifyBusy>(kPeer).empty());

    // Starter's owner ends it: cleared for every game.
    session.Receive(kPeer, EndBusy(cPeerPlayer));
    for (const ConnectionId_t cPlayer : {kHost, kPeer, kOtherPeer})
    {
        const auto cCleared = session.SentTo<NotifyBusy>(cPlayer);
        REQUIRE(cCleared.size() == 1);
        CHECK(cCleared[0]->Kind == Payloads::Busy::kKillMove);
        CHECK(cCleared[0]->Starter == cPeerPlayer);
        CHECK(cCleared[0]->Partner == cWolf);
        CHECK(cCleared[0]->Tick == 250);
        CHECK_FALSE(cCleared[0]->Set);
    }
}

TEST_CASE("Busy: actor removed clears both entries for every game", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Receive(kPeer, AskBusy(cPeerPlayer, cWolf, 400));
    session.Outbox.clear();

    RemoveCharacterRequest removal;
    removal.SessionId = cWolf;
    session.Receive(kHost, removal);
    for (const ConnectionId_t cPlayer : {kHost, kPeer, kOtherPeer})
    {
        const auto cCleared = session.SentTo<NotifyBusy>(cPlayer);
        REQUIRE(cCleared.size() == 1);
        CHECK(cCleared[0]->Starter == cPeerPlayer);
        CHECK(cCleared[0]->Partner == cWolf);
        CHECK_FALSE(cCleared[0]->Set);
    }

    // Attacker is free again.
    session.Outbox.clear();
    const uint32_t cOtherWolf = session.Character(kHost);
    session.Receive(kPeer, AskBusy(cPeerPlayer, cOtherWolf, 450));
    REQUIRE(session.SentTo<NotifyBusy>(kPeer).size() == 1);
    CHECK(session.SentTo<NotifyBusy>(kPeer)[0]->Set);
}

TEST_CASE("Busy: player leaving clears entries its actors started", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);
    session.Receive(kPeer, AskBusy(cPeerPlayer, cWolf, 500));
    session.Outbox.clear();

    session.Leave(kPeer);
    const auto cCleared = session.SentTo<NotifyBusy>(kHost);
    REQUIRE(cCleared.size() == 1);
    CHECK(cCleared[0]->Starter == cPeerPlayer);
    CHECK(cCleared[0]->Partner == cWolf);
    CHECK_FALSE(cCleared[0]->Set);

    // Wolf is free again.
    session.Outbox.clear();
    session.Receive(kOtherPeer, AskBusy(cOtherPlayer, cWolf, 520));
    REQUIRE(session.SentTo<NotifyBusy>(kOtherPeer).size() == 1);
    CHECK(session.SentTo<NotifyBusy>(kOtherPeer)[0]->Set);
}

TEST_CASE("Busy: late joiner receives live entries", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Receive(kPeer, AskBusy(cPeerPlayer, cWolf, 600));

    constexpr ConnectionId_t cLate = 4;
    session.Join(cLate, JoinRequest("Serana"));
    AnnounceCharacterRequest late;
    late.SessionId = session.CharacterId(cLate);
    late.ReferenceId = GameId(0, 0x14);
    session.Receive(cLate, late);

    const auto cSent = session.SentTo<NotifyBusy>(cLate);
    REQUIRE(cSent.size() == 1);
    CHECK(cSent[0]->Kind == Payloads::Busy::kKillMove);
    CHECK(cSent[0]->Starter == cPeerPlayer);
    CHECK(cSent[0]->Partner == cWolf);
    CHECK(cSent[0]->Tick == 600);
    CHECK(cSent[0]->Set);
}

TEST_CASE("Busy: a ridden horse is refused as a kill move victim", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cHorse = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);
    session.Receive(kPeer, RideBusy(cPeerPlayer, cHorse));
    session.Outbox.clear();

    session.Receive(kOtherPeer, AskBusy(cOtherPlayer, cHorse, 700, 11));
    const auto cRefused = session.SentTo<NotifyBusyRefused>(kOtherPeer);
    REQUIRE(cRefused.size() == 1);
    CHECK(cRefused[0]->Why == Payloads::Busy::kBusy);
    CHECK(cRefused[0]->Detail == 11);
}

TEST_CASE("Busy: a game asking for two actors it owns is granted and every game is told", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cHostPlayer = session.Character(kHost);
    const uint32_t cHostGuard = session.Character(kHost);
    session.Outbox.clear();

    session.Receive(kHost, AskBusy(cHostPlayer, cHostGuard, 800, 45));
    for (const ConnectionId_t cPlayer : {kHost, kPeer, kOtherPeer})
    {
        const auto cSet = session.SentTo<NotifyBusy>(cPlayer);
        REQUIRE(cSet.size() == 1);
        CHECK(cSet[0]->Kind == Payloads::Busy::kKillMove);
        CHECK(cSet[0]->Starter == cHostPlayer);
        CHECK(cSet[0]->Partner == cHostGuard);
        CHECK(cSet[0]->Tick == 800);
        CHECK(cSet[0]->Set);
    }
    CHECK(session.SentTo<NotifyBusyRefused>(kHost).empty());
}
