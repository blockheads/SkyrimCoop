// HostHolds: action holds, one hold per actor (one-simulator.md, "Action holds").
#include "session.h"
#include <copy/Holds/ActionHolds.h>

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
    REQUIRE(Refusals(session, kPeer).size() == 1);
    CHECK(Refusals(session, kPeer)[0]->Reason == Payloads::Hold::kHeld);

    // A player in a hold leaves: the hold ends, its other members back (the wolf to the host).
    session.Outbox.clear();
    session.Leave(kOtherPeer);
    REQUIRE(session.SentTo<NotifyHoldEnd>(kPeer).size() == 1);
    // The wolf is free for another.
    session.Outbox.clear();
    session.Receive(kPeer, KillMoveHold(cPeerPlayer, cWolf));
    CHECK(Grants(session, kPeer).size() == 1);
}

TEST_CASE("Holds: an older hold's end, or one naming none, is not this hold's", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cHorse = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    session.Receive(kPeer, RideHold(cPeerPlayer, cHorse));
    session.Receive(kPeer, HoldEnded(1));
    session.Outbox.clear();
    session.Receive(kPeer, RideHold(cPeerPlayer, cHorse));
    const auto cRide = Grants(session, kHost);
    REQUIRE(cRide.size() == 1);
    CHECK(cRide[0]->HoldId == 2);

    session.Outbox.clear();
    session.Receive(kPeer, HoldEnded(1));
    session.Receive(kPeer, HoldEnded(0));
    CHECK(session.SentTo<NotifyHoldEnd>(kHost).empty());
    session.Receive(kPeer, HoldEnded(2));
    const auto cEnds = session.SentTo<NotifyHoldEnd>(kHost);
    REQUIRE(cEnds.size() == 1);
    CHECK(cEnds[0]->HoldId == 2);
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
    session.Outbox.clear();
    session.Receive(kOtherPeer, RideHold(cOtherPlayer, cHorse));
    CHECK(Refusals(session, kOtherPeer).empty());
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
    // The hold is over: its attacker is free for another.
    session.Outbox.clear();
    session.Receive(kPeer, KillMoveHold(cPeerPlayer, session.Character(kHost)));
    CHECK(Refusals(session, kPeer).empty());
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
    const auto cHolds = Grants(session, cLate);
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

TEST_CASE("Rides: a rider's get-on begun again is told to the other games, from its rider's game alone", "[HostAuthority][holds][mounts]")
{
    // mounts.md, "A horse taken back mid-pair": the engine retries a refused get-on, and a copy taken off between
    // tries is seated again by NotifyMount. The ride's hold is asked for once.
    Session session;
    const uint32_t cHorse = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    (void)session.Character(kOtherPeer);
    MountRequest again;
    again.RiderId = cPeerPlayer;
    again.MountId = cHorse;

    // No ride yet: nothing to tell.
    session.Outbox.clear();
    session.Receive(kPeer, again);
    CHECK(session.SentTo<NotifyMount>(kHost).empty());

    session.Receive(kPeer, RideHold(cPeerPlayer, cHorse));
    session.Outbox.clear();
    session.Receive(kOtherPeer, again); // not its rider
    CHECK(session.SentTo<NotifyMount>(kHost).empty());
    session.Receive(kPeer, again);
    CHECK(session.SentTo<NotifyMount>(kHost).size() == 1);
    CHECK(session.SentTo<NotifyMount>(kOtherPeer).size() == 1);
    CHECK(session.SentTo<NotifyMount>(kPeer).empty());
    CHECK(Grants(session, kHost).empty()); // no second hold
}

TEST_CASE("Holds: an ask for an unowned actor or no members is refused to the sender only", "[HostAuthority][holds]")
{
    Session session;
    const uint32_t cWolf = session.Character(kHost);
    const uint32_t cPeerPlayer = session.Character(kPeer);
    const uint32_t cOtherPlayer = session.Character(kOtherPeer);

    // Asking for another game's actor: refused to the sender alone so the real owner's asks are untouched.
    session.Outbox.clear();
    session.Receive(kPeer, KillMoveHold(cOtherPlayer, cWolf));
    REQUIRE(Refusals(session, kPeer).size() == 1);
    CHECK(Refusals(session, kPeer)[0]->Reason == Payloads::Hold::kNotOwner);
    CHECK(Refusals(session, kPeer)[0]->HoldId == 0);
    CHECK(Refusals(session, kHost).empty());
    CHECK(Refusals(session, kOtherPeer).empty());

    // Asking with no members: refused to the sender alone as well.
    session.Outbox.clear();
    HoldRequest empty;
    empty.Kind = Payloads::Hold::kKillMove;
    empty.ForId = cPeerPlayer;
    empty.Tick = 100;
    session.Receive(kPeer, empty);
    REQUIRE(Refusals(session, kPeer).size() == 1);
    CHECK(Refusals(session, kPeer)[0]->Reason == Payloads::Hold::kNotOwner);
    CHECK(Refusals(session, kHost).empty());
    CHECK(Refusals(session, kOtherPeer).empty());
}
