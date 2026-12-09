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
    RequestHealthChangeBroadcast hit;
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
        const auto cHolds = session.SentTo<NotifyHold>(cPlayer);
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
    CHECK(session.SentTo<NotifyHold>(kHost).empty());
    const auto cRefused = session.SentTo<NotifyHoldRefused>(kOtherPeer);
    REQUIRE(cRefused.size() == 1);
    CHECK(cRefused[0]->Reason == Payloads::Hold::kHeld);
    CHECK(session.SentTo<NotifyHoldRefused>(kHost).size() == 1);

    // Its members given back: the wolf the host's again, the hold ended with its last member. A wolf killed meanwhile
    // died on the holder's game, as its owner's: the give-back says only where it is.
    session.Outbox.clear();
    ActorGiveBackRequest attacker;
    attacker.ActorId = cPeerPlayer;
    attacker.HoldId = 1;
    ActorGiveBackRequest giveBack;
    giveBack.ActorId = cWolf;
    giveBack.HoldId = 1;
    giveBack.Tick = 4200;
    session.Receive(kOtherPeer, giveBack); // not its hold
    CHECK(session.SentTo<NotifyActorGiveBack>(kHost).empty());
    session.Receive(kPeer, attacker);
    session.Receive(kPeer, giveBack);
    const auto cBack = session.SentTo<NotifyActorGiveBack>(kHost);
    REQUIRE(cBack.size() == 2);
    CHECK_FALSE(cBack[0]->Taken);
    CHECK_FALSE(cBack[0]->Ended);
    CHECK(cBack[1]->Tick == 4200);
    CHECK(cBack[1]->Taken);
    CHECK(cBack[1]->Ended);
    CHECK(OwnerSeen(session, cWolf, kOtherPeer) == kHost);

    // On its way back, held by nobody: a kill reported dead settles first.
    session.Outbox.clear();
    session.Receive(kOtherPeer, Hold(cOtherPlayer, cWolf));
    CHECK(session.SentTo<NotifyHoldRefused>(kOtherPeer).size() == 1);
    session.Taken(cWolf);

    // Free again: the next hold holds.
    session.Outbox.clear();
    session.Receive(kOtherPeer, Hold(cOtherPlayer, cWolf));
    CHECK(session.SentTo<NotifyHold>(kHost).size() == 1);
}

TEST_CASE("Kill moves: crossed kill moves between two players, the host's first hold holds and neither changes owner", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);
    session.Outbox.clear();

    session.Receive(kPeer, Hold(cPeerPlayer, cOtherPlayer, true));
    session.Receive(kOtherPeer, Hold(cOtherPlayer, cPeerPlayer, true));
    CHECK(session.SentTo<NotifyHold>(kOtherPeer).size() == 1);
    const auto cRefused = session.SentTo<NotifyHoldRefused>(kOtherPeer);
    REQUIRE(cRefused.size() == 1);
    CHECK(cRefused[0]->ForId == cOtherPlayer);
    CHECK(cRefused[0]->Reason == Payloads::Hold::kHeld);
    CHECK(OwnerSeen(session, cOtherPlayer, kPeer) == kOtherPeer);
}

TEST_CASE("Kill moves: a hold on an NPC that cannot pair (dead, its graph stopped) is refused as such", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.CannotPair.insert(cWolf);
    session.Outbox.clear();

    session.Receive(kPeer, Hold(cPeerPlayer, cWolf));
    CHECK(session.SentTo<NotifyHold>(kPeer).empty());
    const auto cRefused = session.SentTo<NotifyHoldRefused>(kPeer);
    REQUIRE(cRefused.size() == 1);
    CHECK(cRefused[0]->Reason == Payloads::Hold::kCannotTake);
    CHECK(OwnerSeen(session, cWolf, kPeer) == kHost);
}

TEST_CASE("Kill moves: a hold for an actor that is not the sender's is dropped", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Outbox.clear();
    session.Receive(kOtherPeer, Hold(cPeerPlayer, cWolf));
    CHECK(session.Outbox.empty());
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
    const auto cBack = session.SentTo<NotifyActorGiveBack>(kHost);
    REQUIRE(cBack.size() == 2);
    CHECK(std::ranges::any_of(cBack, [&](const auto* apBack) { return apBack->ActorId == cWolf && apBack->Taken; }));
    CHECK(std::ranges::any_of(cBack, [&](const auto* apBack) { return apBack->Ended; }));
    CHECK(OwnerSeen(session, cWolf, kOtherPeer) == kHost);
    session.Taken(cWolf);
    session.Outbox.clear();
    session.Receive(kOtherPeer, Hold(cOtherPlayer, cWolf));
    CHECK(session.SentTo<NotifyHold>(kHost).size() == 1);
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

TEST_CASE("Kill moves: a victim's death on its holder's game goes to its owner's game, from its holder only", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);
    HoldKillRequest kill;
    kill.VictimId = cWolf;
    kill.KillerId = cPeerPlayer;

    // No hold on it: nobody's word kills it.
    session.Outbox.clear();
    session.Receive(kPeer, kill);
    CHECK(session.SentTo<NotifyHoldKill>(kHost).empty());

    session.Receive(kPeer, Hold(cPeerPlayer, cWolf, true)); // locked, as a kill move asks: the host's still
    session.Outbox.clear();
    // Another game, or another killer than the hold's actor: refused.
    session.Receive(kOtherPeer, kill);
    HoldKillRequest other = kill;
    other.KillerId = cOtherPlayer;
    session.Receive(kPeer, other);
    CHECK(session.SentTo<NotifyHoldKill>(kHost).empty());

    session.Receive(kPeer, kill);
    const auto cWords = session.SentTo<NotifyHoldKill>(kHost);
    REQUIRE(cWords.size() == 1);
    CHECK(cWords[0]->VictimId == cWolf);
    CHECK(cWords[0]->KillerId == cPeerPlayer);
    CHECK(session.SentTo<NotifyHoldKill>(kOtherPeer).empty());

    // A player victim: the word goes to its own game.
    Session players;
    const uint32_t cKiller = players.Character(kPeer);
    const uint32_t cVictim = players.Character(kOtherPeer);
    players.Receive(kPeer, Hold(cKiller, cVictim, true));
    players.Outbox.clear();
    HoldKillRequest word;
    word.VictimId = cVictim;
    word.KillerId = cKiller;
    players.Receive(kPeer, word);
    CHECK(players.SentTo<NotifyHoldKill>(kOtherPeer).size() == 1);
    CHECK(players.SentTo<NotifyHoldKill>(kHost).empty());
}
