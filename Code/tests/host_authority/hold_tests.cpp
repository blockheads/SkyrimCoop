// HostHolds: action holds, one hold per actor (one-simulator.md, "Action holds").
#include "session.h"
#include <animation/ActionHolds.h>

namespace
{
// Whose game moves aActor: its owner's movement goes to the others.
bool MovedBy(Session& aSession, uint32_t aActor, ConnectionId_t aMover, ConnectionId_t aWatcher)
{
    aSession.Outbox.clear();
    ReferencesMoveRequest moved;
    moved.Updates[aActor] = {};
    aSession.Receive(aMover, moved);
    return !aSession.SentTo<NotifyReferencesMove>(aWatcher).empty();
}

// The members a NotifyHoldEnd says are back, a taken one first.
bool Back(const NotifyHoldEnd& acEnd, uint32_t aActor, bool aTaken)
{
    return std::ranges::any_of(acEnd.Members, [&](const HoldMember& acMember) { return acMember.ActorId == aActor && acMember.Take == aTaken; });
}
} // namespace

TEST_CASE("Holds: all or none: one member held refuses the hold, and a removed member ends its hold", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);

    // The other player is busy in its own kill move on the wolf: a kill move naming it and anyone else is refused
    // whole, the free member untouched.
    session.Receive(kOtherPeer, KillMoveHold(cOtherPlayer, cWolf));
    session.Outbox.clear();
    session.Receive(kPeer, KillMoveHold(cPeerPlayer, cOtherPlayer, true));
    REQUIRE(session.SentTo<NotifyHoldRefused>(kPeer).size() == 1);
    CHECK(session.SentTo<NotifyHoldRefused>(kPeer)[0]->Reason == Payloads::Hold::kHeld);

    // A player in a hold leaves: the hold ends, its other members back (the wolf to the host).
    session.Outbox.clear();
    session.Leave(kOtherPeer);
    const auto cEnds = session.SentTo<NotifyHoldEnd>(kPeer);
    REQUIRE(cEnds.size() == 1);
    CHECK(Back(*cEnds[0], cWolf, true));
}

TEST_CASE("Holds: an end after the hold passed to a passenger is not the holder's word", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cHorse = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);
    session.Receive(kPeer, RideHold(cPeerPlayer, cHorse));
    BoardRequest board;
    board.RiderId = cOtherPlayer;
    board.MountId = cHorse;
    session.Receive(kOtherPeer, board);
    session.Outbox.clear();

    // The driver gets off: its passenger's game holds the horse, every game told.
    DismountRequest off;
    off.RiderId = cPeerPlayer;
    off.MountId = cHorse;
    session.Receive(kPeer, off);
    const auto cHolds = session.SentTo<NotifyHold>(kHost);
    REQUIRE(cHolds.size() == 1);
    CHECK(cHolds[0]->ForId == cOtherPlayer);

    // Its game's end of the first hold, after its last update, comes too late to count.
    session.Outbox.clear();
    session.Receive(kPeer, HoldEnded(1, cHorse));
    session.Receive(kPeer, HoldEnded(2, cHorse)); // nor is the passenger's hold its own
    CHECK(session.SentTo<NotifyHoldEnd>(kHost).empty());
    CHECK(MovedBy(session, cHorse, kOtherPeer, kHost));
}

TEST_CASE("Holds: an older hold's end, or one naming none, is not this hold's", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cHorse = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Receive(kPeer, RideHold(cPeerPlayer, cHorse));
    session.Receive(kPeer, HoldEnded(1, cHorse));
    session.Taken(cHorse);
    session.Outbox.clear();
    session.Receive(kPeer, RideHold(cPeerPlayer, cHorse));
    const auto cRide = session.SentTo<NotifyHold>(kHost);
    REQUIRE(cRide.size() == 1);
    CHECK(cRide[0]->HoldId == 2);

    session.Outbox.clear();
    session.Receive(kPeer, HoldEnded(1, cHorse));
    session.Receive(kPeer, HoldEnded(0, cHorse));
    CHECK(session.SentTo<NotifyHoldEnd>(kHost).empty());
    session.Receive(kPeer, HoldEnded(2, cHorse, 4242));
    const auto cEnds = session.SentTo<NotifyHoldEnd>(kHost);
    REQUIRE(cEnds.size() == 1);
    CHECK(cEnds[0]->HoldId == 2);
    CHECK(Back(*cEnds[0], cHorse, true));
    // Where its holder left it, for the host's game to take it from.
    REQUIRE(cEnds[0]->Left.size() == 1);
    CHECK(cEnds[0]->Left[0].Tick == 4242);
}

TEST_CASE("Holds: a horse given back with its rider still marked ends the ride", "[HostAuthority][holds]")
{
    // Its rider's game could not take it (a player's summon): it gives it back at once, with no dismount.
    Session session;
    const uint32_t cHorse = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);
    session.Receive(kPeer, RideHold(cPeerPlayer, cHorse));
    session.Outbox.clear();
    session.Receive(kPeer, HoldEnded(1));
    REQUIRE(session.SentTo<NotifyDismount>(kOtherPeer).size() == 1);
    CHECK(session.SentTo<NotifyDismount>(kOtherPeer)[0]->RiderId == cPeerPlayer);
    session.Taken(cHorse);
    session.Outbox.clear();
    session.Receive(kOtherPeer, RideHold(cOtherPlayer, cHorse));
    CHECK(session.SentTo<NotifyHoldRefused>(kOtherPeer).empty());
}

TEST_CASE("Holds: a player joining while an actor is on its way back gets the host's copy of it", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Receive(kPeer, KillMoveHold(cPeerPlayer, cWolf));
    session.Receive(kPeer, HoldEnded(1, cWolf));

    constexpr ConnectionId_t cLate = 4;
    session.Join(cLate, JoinRequest("Serana"));
    AnnounceCharacterRequest late;
    late.SessionId = session.CharacterId(cLate);
    late.ReferenceId = GameId(0, 0x14);
    session.Receive(cLate, late);
    CHECK(std::ranges::any_of(session.SentTo<NotifyCharacterSpawn>(cLate), [&](const auto* apSpawn) { return apSpawn->SessionId == cWolf; }));
}

TEST_CASE("Holds: a member removed ends its hold, its other members back", "[HostAuthority][holds]")
{
    // The NPC victim unloads on the holder's game mid-hold.
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Receive(kPeer, KillMoveHold(cPeerPlayer, cWolf));
    session.Outbox.clear();
    RemoveCharacterRequest removal;
    removal.SessionId = cWolf;
    session.Receive(kPeer, removal);
    const auto cEnds = session.SentTo<NotifyHoldEnd>(kHost);
    REQUIRE(cEnds.size() == 1);
    CHECK(cEnds[0]->HoldId == 1);
    CHECK(Back(*cEnds[0], cPeerPlayer, false));
    CHECK_FALSE(Back(*cEnds[0], cWolf, true)); // gone: nothing to take back
    // The hold is over: its attacker is free for another.
    session.Outbox.clear();
    session.Receive(kPeer, KillMoveHold(cPeerPlayer, session.Character(kHost)));
    CHECK(session.SentTo<NotifyHoldRefused>(kPeer).empty());
}

TEST_CASE("Holds: a player joining while a kill move is held hears the hold", "[HostAuthority][holds]")
{
    // Its replay of the attacker's kill move goes by the answer (ActionHolds): a taken victim has no stream half.
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Receive(kPeer, KillMoveHold(cPeerPlayer, cWolf));

    constexpr ConnectionId_t cLate = 4;
    session.Join(cLate, JoinRequest("Serana"));
    AnnounceCharacterRequest late;
    late.SessionId = session.CharacterId(cLate);
    late.ReferenceId = GameId(0, 0x14);
    session.Receive(cLate, late);
    const auto cHolds = session.SentTo<NotifyHold>(cLate);
    REQUIRE(cHolds.size() == 1);
    CHECK(cHolds[0]->ForId == cPeerPlayer);
}

TEST_CASE("Holds: a player joining while a guest rides a horse gets the rider's word on its effects", "[HostAuthority][holds][effects]")
{
    // Review of #129: a guest's horse's spawn came from the host's copy, whose own list never holds the owner's effects.
    Session session;
    const uint32_t cHorse = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Receive(kPeer, RideHold(cPeerPlayer, cHorse));
    ActiveEffectsRequest effects;
    effects.SessionId = cHorse;
    effects.EffectIds = {GameId(0, 0x12F03)};
    effects.Held = {{GameId(0, 0xA0370), GameId(0, 0x9F28F)}};
    session.Receive(kPeer, effects);

    constexpr ConnectionId_t cLate = 4;
    session.Join(cLate, JoinRequest("Serana"));
    AnnounceCharacterRequest late;
    late.SessionId = session.CharacterId(cLate);
    late.ReferenceId = GameId(0, 0x14);
    session.Receive(cLate, late);
    const auto cSpawns = session.SentTo<NotifyCharacterSpawn>(cLate);
    const auto cSpawn = std::ranges::find_if(cSpawns, [&](const auto* apSpawn) { return apSpawn->SessionId == cHorse; });
    REQUIRE(cSpawn != cSpawns.end());
    CHECK((*cSpawn)->HeldEffects == effects.Held);
    CHECK((*cSpawn)->EffectIds == effects.EffectIds);
}
