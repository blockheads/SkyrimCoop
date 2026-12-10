// Kill moves as action holds (HostHolds; one-simulator.md, "Action holds").
#include "session.h"

namespace
{
HoldRequest Hold(uint32_t aActor, uint32_t aVictim, bool aVictimIsPlayer = false)
{
    return KillMoveHold(aActor, aVictim, aVictimIsPlayer);
}

// Whose game a hit on aActor is sent to: its owner's.
ConnectionId_t OwnerSeen(Session& aSession, uint32_t aActor, ConnectionId_t aHitter)
{
    aSession.Outbox.clear();
    HealthChangeBroadcastRequest hit;
    hit.Id = aActor;
    hit.DeltaHealth = -1.f;
    aSession.Receive(aHitter, hit);
    for (const ConnectionId_t cPlayer : {kHost, kPeer, kOtherPeer})
        if (!aSession.SentTo<NotifyHealthChangeBroadcast>(cPlayer).empty())
            return cPlayer;
    return 0;
}
} // namespace

TEST_CASE("Kill moves: the first hold on a host NPC holds, the NPC its holder's game's until the pair is done", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);
    session.Outbox.clear();

    session.Receive(kPeer, Hold(cPeerPlayer, cWolf));
    for (const ConnectionId_t cPlayer : {kHost, kPeer, kOtherPeer})
    {
        // One hold on both: the attacker locked, the wolf taken.
        const auto cHolds = Grants(session, cPlayer);
        REQUIRE(cHolds.size() == 1);
        CHECK(cHolds[0]->ForId == cPeerPlayer);
        CHECK(cHolds[0]->HoldId == 1);
        REQUIRE(cHolds[0]->Members.size() == 2);
        CHECK(cHolds[0]->Members[1].ActorId == cWolf);
        CHECK(cHolds[0]->Members[1].Take);
    }
    CHECK(OwnerSeen(session, cWolf, kOtherPeer) == kPeer);
    CHECK(OwnerSeen(session, cPeerPlayer, kOtherPeer) == kPeer); // locked, its owner's still

    // Another player's kill move on the same wolf within the round trip: refused as held, told to every game.
    session.Outbox.clear();
    session.Receive(kOtherPeer, Hold(cOtherPlayer, cWolf));
    CHECK(Grants(session, kHost).empty());
    const auto cRefused = Refusals(session, kOtherPeer);
    REQUIRE(cRefused.size() == 1);
    CHECK(cRefused[0]->Reason == Payloads::Hold::kHeld);
    CHECK(Refusals(session, kHost).size() == 1);

    // The hold let go: both back at once, the wolf the host's again. A wolf killed meanwhile died on the holder's
    // game, as its owner's: the end says only where it is.
    session.Outbox.clear();
    session.Receive(kOtherPeer, HoldEnded(1)); // not its hold
    CHECK(session.SentTo<NotifyHoldEnd>(kHost).empty());
    session.Receive(kPeer, HoldEnded(1));
    const auto cEnds = session.SentTo<NotifyHoldEnd>(kHost);
    REQUIRE(cEnds.size() == 1);
    CHECK(cEnds[0]->HoldId == 1);
    CHECK(OwnerSeen(session, cWolf, kOtherPeer) == kHost);

    // Free again: the next hold holds.
    session.Outbox.clear();
    session.Receive(kOtherPeer, Hold(cOtherPlayer, cWolf));
    CHECK(Grants(session, kHost).size() == 1);
}

TEST_CASE("Kill moves: crossed kill moves between two players, the host's first hold holds and neither changes owner", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);
    session.Outbox.clear();

    session.Receive(kPeer, Hold(cPeerPlayer, cOtherPlayer, true));
    session.Receive(kOtherPeer, Hold(cOtherPlayer, cPeerPlayer, true));
    CHECK(Grants(session, kOtherPeer).size() == 1);
    const auto cRefused = Refusals(session, kOtherPeer);
    REQUIRE(cRefused.size() == 1);
    CHECK(cRefused[0]->ForId == cOtherPlayer);
    CHECK(cRefused[0]->Reason == Payloads::Hold::kHeld);
    CHECK(OwnerSeen(session, cOtherPlayer, kPeer) == kOtherPeer);
}

TEST_CASE("Kill moves: a busy request on an NPC that cannot pair (dead, its graph stopped) is refused as such", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.CannotPair.insert(cWolf);
    session.Outbox.clear();

    BusyRequest ask;
    ask.Kind = Payloads::Busy::kKillMove;
    ask.Starter = cPeerPlayer;
    ask.Partner = cWolf;
    ask.Tick = 100;
    ask.Detail = 45;
    session.Receive(kPeer, ask);
    CHECK(session.SentTo<NotifyBusy>(kPeer).empty());
    const auto cRefused = session.SentTo<NotifyBusyRefused>(kPeer);
    REQUIRE(cRefused.size() == 1);
    CHECK(cRefused[0]->Why == Payloads::Busy::kCannotPair);
    CHECK(cRefused[0]->Detail == 45);
    CHECK(session.SentTo<NotifyBusyRefused>(kHost).empty());
    CHECK(OwnerSeen(session, cWolf, kPeer) == kHost);
}

TEST_CASE("Kill moves: a hold for an actor that is not the sender's is refused to the sender only", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Outbox.clear();
    session.Receive(kOtherPeer, Hold(cPeerPlayer, cWolf));
    REQUIRE(Refusals(session, kOtherPeer).size() == 1);
    CHECK(Refusals(session, kOtherPeer)[0]->Reason == Payloads::Hold::kNotOwner);
    CHECK(Grants(session, kOtherPeer).empty());
    CHECK(Refusals(session, kHost).empty());
    CHECK(Refusals(session, kPeer).empty());
}

TEST_CASE("Kill moves: a holder gone gives the NPC back and frees its holds", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);
    session.Receive(kPeer, Hold(cPeerPlayer, cWolf));
    session.Outbox.clear();

    session.Leave(kPeer);
    const auto cEnds = session.SentTo<NotifyHoldEnd>(kHost);
    REQUIRE(cEnds.size() == 1);
    CHECK(OwnerSeen(session, cWolf, kOtherPeer) == kHost);
    session.Outbox.clear();
    session.Receive(kOtherPeer, Hold(cOtherPlayer, cWolf));
    CHECK(Grants(session, kHost).size() == 1);
}

TEST_CASE("Kill moves: a player joining while an NPC is lent gets it, as the host's game has it", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Receive(kPeer, Hold(cPeerPlayer, cWolf));
    REQUIRE(OwnerSeen(session, cWolf, kHost) == kPeer);

    // The host's game lists only its own actors at a join; the lent wolf is a copy there.
    constexpr ConnectionId_t cLate = 4;
    session.Join(cLate, JoinRequest("Serana"));
    AnnounceCharacterRequest late;
    late.SessionId = session.CharacterId(cLate);
    late.ReferenceId = GameId(0, 0x14);
    session.Receive(cLate, late);
    CHECK(std::ranges::any_of(session.SentTo<NotifyCharacterSpawn>(cLate), [&](const auto* apSpawn) { return apSpawn->SessionId == cWolf; }));
}

TEST_CASE("Kill moves: a victim's death on its starter's game goes to its owner's game, from its starter only", "[HostAuthority][busy]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    (void)session.Character(kOtherPeer);
    ActorKillRequest kill;
    kill.Id = cWolf;
    kill.KillerId = cPeerPlayer;

    // Not busy: nobody's word kills it.
    session.Outbox.clear();
    session.Receive(kPeer, kill);
    CHECK(session.SentTo<NotifyActorKill>(kHost).empty());

    BusyRequest ask;
    ask.Kind = Payloads::Busy::kKillMove;
    ask.Starter = cPeerPlayer;
    ask.Partner = cWolf;
    ask.Tick = 100;
    session.Receive(kPeer, ask);
    session.Outbox.clear();
    // Another game than its starter: refused.
    session.Receive(kOtherPeer, kill);
    CHECK(session.SentTo<NotifyActorKill>(kHost).empty());

    session.Receive(kPeer, kill);
    const auto cWords = session.SentTo<NotifyActorKill>(kHost);
    REQUIRE(cWords.size() == 1);
    CHECK(cWords[0]->Id == cWolf);
    CHECK(cWords[0]->KillerId == cPeerPlayer);
    CHECK(session.SentTo<NotifyActorKill>(kOtherPeer).empty());

    // A player victim: the word goes to its own game.
    Session players;
    const uint32_t cKiller = players.Character(kPeer);
    const uint32_t cVictim = players.Character(kOtherPeer);
    BusyRequest playerAsk;
    playerAsk.Kind = Payloads::Busy::kKillMove;
    playerAsk.Starter = cKiller;
    playerAsk.Partner = cVictim;
    playerAsk.Tick = 100;
    players.Receive(kPeer, playerAsk);
    players.Outbox.clear();
    ActorKillRequest word;
    word.Id = cVictim;
    word.KillerId = cKiller;
    players.Receive(kPeer, word);
    CHECK(players.SentTo<NotifyActorKill>(kOtherPeer).size() == 1);
    CHECK(players.SentTo<NotifyActorKill>(kHost).empty());
}
