// HostLocks: one player at a time with an actor per kind (docs/design/sync-kinds.md).
#include "session.h"

namespace
{
LockRequest AskLock(uint32_t aStarter, uint32_t aPartner, uint64_t aTick = 100, uint32_t aDetail = 45,
                    uint8_t aKind = Payloads::Lock::kKillMove)
{
    LockRequest request;
    request.Kind = aKind;
    request.Starter = aStarter;
    request.Partner = aPartner;
    request.Tick = aTick;
    request.Action.ActionId = aDetail;
    return request;
}

LockEndRequest EndLock(uint32_t aStarter, uint8_t aKind = Payloads::Lock::kKillMove)
{
    LockEndRequest request;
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

    session.Receive(kPeer, AskLock(cPeerPlayer, cWolf, 250, 77));
    for (const ConnectionId_t cPlayer : {kHost, kPeer, kOtherPeer})
    {
        const auto cSet = session.SentTo<NotifyLock>(cPlayer);
        REQUIRE(cSet.size() == 1);
        CHECK(cSet[0]->Kind == Payloads::Lock::kKillMove);
        CHECK(cSet[0]->Starter == cPeerPlayer);
        CHECK(cSet[0]->Partner == cWolf);
        CHECK(cSet[0]->Tick == 250);
        CHECK(cSet[0]->Set);
    }
    CHECK(session.SentTo<NotifyLockRefused>(kPeer).empty());

    // Either actor busy in the same kind: refused to the asker only, carrying Detail as sent.
    session.Outbox.clear();
    session.Receive(kOtherPeer, AskLock(cOtherPlayer, cWolf, 300, 99));
    const auto cRefused = session.SentTo<NotifyLockRefused>(kOtherPeer);
    REQUIRE(cRefused.size() == 1);
    CHECK(cRefused[0]->Kind == Payloads::Lock::kKillMove);
    CHECK(cRefused[0]->Starter == cOtherPlayer);
    CHECK(cRefused[0]->Partner == cWolf);
    CHECK(cRefused[0]->Tick == 300);
    CHECK(cRefused[0]->Detail == 99);
    CHECK(cRefused[0]->Why == Payloads::Lock::kLocked);
    CHECK(session.SentTo<NotifyLockRefused>(kHost).empty());
    CHECK(session.SentTo<NotifyLockRefused>(kPeer).empty());
    CHECK(session.SentTo<NotifyLock>(kHost).empty());

    // Asking for the starter as partner is also busy (both actors are set).
    session.Outbox.clear();
    session.Receive(kOtherPeer, AskLock(cOtherPlayer, cPeerPlayer, 310, 42));
    REQUIRE(session.SentTo<NotifyLockRefused>(kOtherPeer).size() == 1);
    CHECK(session.SentTo<NotifyLockRefused>(kOtherPeer)[0]->Why == Payloads::Lock::kLocked);
    CHECK(session.SentTo<NotifyLockRefused>(kPeer).empty());
}

TEST_CASE("Busy: non-owner and missing partner are refused to the asker only", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Outbox.clear();

    // Asker does not own Starter.
    session.Receive(kOtherPeer, AskLock(cPeerPlayer, cWolf, 100, 55));
    const auto cNotOwner = session.SentTo<NotifyLockRefused>(kOtherPeer);
    REQUIRE(cNotOwner.size() == 1);
    CHECK(cNotOwner[0]->Why == Payloads::Lock::kNotOwner);
    CHECK(cNotOwner[0]->Detail == 55);
    CHECK(session.SentTo<NotifyLockRefused>(kHost).empty());
    CHECK(session.SentTo<NotifyLockRefused>(kPeer).empty());

    // Partner does not exist: kNotAllowed to asker only.
    session.Outbox.clear();
    session.Receive(kPeer, AskLock(cPeerPlayer, 999999, 120, 66));
    const auto cMissing = session.SentTo<NotifyLockRefused>(kPeer);
    REQUIRE(cMissing.size() == 1);
    CHECK(cMissing[0]->Why == Payloads::Lock::kNotAllowed);
    CHECK(cMissing[0]->Detail == 66);
    CHECK(session.SentTo<NotifyLockRefused>(kHost).empty());
}

TEST_CASE("Busy: only the starter's owner may end it", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Receive(kPeer, AskLock(cPeerPlayer, cWolf, 250));
    session.Outbox.clear();

    // Host (owns victim) and another peer cannot end peer's busy entry.
    session.Receive(kHost, EndLock(cPeerPlayer));
    session.Receive(kOtherPeer, EndLock(cPeerPlayer));
    session.Receive(kHost, EndLock(cWolf));
    CHECK(session.SentTo<NotifyLock>(kHost).empty());
    CHECK(session.SentTo<NotifyLock>(kPeer).empty());

    // Starter's owner ends it: cleared for every game.
    session.Receive(kPeer, EndLock(cPeerPlayer));
    for (const ConnectionId_t cPlayer : {kHost, kPeer, kOtherPeer})
    {
        const auto cCleared = session.SentTo<NotifyLock>(cPlayer);
        REQUIRE(cCleared.size() == 1);
        CHECK(cCleared[0]->Kind == Payloads::Lock::kKillMove);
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
    session.Receive(kPeer, AskLock(cPeerPlayer, cWolf, 400));
    session.Outbox.clear();

    RemoveCharacterRequest removal;
    removal.SessionId = cWolf;
    session.Receive(kHost, removal);
    for (const ConnectionId_t cPlayer : {kHost, kPeer, kOtherPeer})
    {
        const auto cCleared = session.SentTo<NotifyLock>(cPlayer);
        REQUIRE(cCleared.size() == 1);
        CHECK(cCleared[0]->Starter == cPeerPlayer);
        CHECK(cCleared[0]->Partner == cWolf);
        CHECK_FALSE(cCleared[0]->Set);
    }

    // Attacker is free again.
    session.Outbox.clear();
    const uint32_t cOtherWolf = session.Character(kHost);
    session.Receive(kPeer, AskLock(cPeerPlayer, cOtherWolf, 450));
    REQUIRE(session.SentTo<NotifyLock>(kPeer).size() == 1);
    CHECK(session.SentTo<NotifyLock>(kPeer)[0]->Set);
}

TEST_CASE("Busy: player leaving clears entries its actors started", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);
    session.Receive(kPeer, AskLock(cPeerPlayer, cWolf, 500));
    session.Outbox.clear();

    session.Leave(kPeer);
    const auto cCleared = session.SentTo<NotifyLock>(kHost);
    REQUIRE(cCleared.size() == 1);
    CHECK(cCleared[0]->Starter == cPeerPlayer);
    CHECK(cCleared[0]->Partner == cWolf);
    CHECK_FALSE(cCleared[0]->Set);

    // Wolf is free again.
    session.Outbox.clear();
    session.Receive(kOtherPeer, AskLock(cOtherPlayer, cWolf, 520));
    REQUIRE(session.SentTo<NotifyLock>(kOtherPeer).size() == 1);
    CHECK(session.SentTo<NotifyLock>(kOtherPeer)[0]->Set);
}

TEST_CASE("Busy: late joiner receives live entries", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Receive(kPeer, AskLock(cPeerPlayer, cWolf, 600));

    constexpr ConnectionId_t cLate = 4;
    session.Join(cLate, JoinRequest("Serana"));
    AnnounceCharacterRequest late;
    late.SessionId = session.CharacterId(cLate);
    late.ReferenceId = GameId(0, 0x14);
    session.Receive(cLate, late);

    const auto cSent = session.SentTo<NotifyLock>(cLate);
    REQUIRE(cSent.size() == 1);
    CHECK(cSent[0]->Kind == Payloads::Lock::kKillMove);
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
    session.Receive(kPeer, RideLock(cPeerPlayer, cHorse));
    session.Outbox.clear();

    session.Receive(kOtherPeer, AskLock(cOtherPlayer, cHorse, 700, 11));
    const auto cRefused = session.SentTo<NotifyLockRefused>(kOtherPeer);
    REQUIRE(cRefused.size() == 1);
    CHECK(cRefused[0]->Why == Payloads::Lock::kLocked);
    CHECK(cRefused[0]->Detail == 11);
}

TEST_CASE("Busy: a game asking for two actors it owns is granted and every game is told", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cHostPlayer = session.Character(kHost);
    const uint32_t cHostGuard = session.Character(kHost);
    session.Outbox.clear();

    session.Receive(kHost, AskLock(cHostPlayer, cHostGuard, 800, 45));
    for (const ConnectionId_t cPlayer : {kHost, kPeer, kOtherPeer})
    {
        const auto cSet = session.SentTo<NotifyLock>(cPlayer);
        REQUIRE(cSet.size() == 1);
        CHECK(cSet[0]->Kind == Payloads::Lock::kKillMove);
        CHECK(cSet[0]->Starter == cHostPlayer);
        CHECK(cSet[0]->Partner == cHostGuard);
        CHECK(cSet[0]->Tick == 800);
        CHECK(cSet[0]->Set);
    }
    CHECK(session.SentTo<NotifyLockRefused>(kHost).empty());
}
