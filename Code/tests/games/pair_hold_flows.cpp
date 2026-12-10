// Kill moves as action holds (docs/re/systems/kill-moves.md): the host's first hold holds and locks both actors;
// nothing changes hands. The victim's own game plays its half and kills it at its clip's blow, an NPC as a player.
#include <animation/GraphStream.h>
#include <animation/RemoteAnimationComponent.h>
#include <Messages/CharacterMessages.h>
#include "Fixtures.h"
#include <actorstate/HealthChangeEvent.h>

#include <core/FormIdComponent.h>
#include <copy/Holds/HoldService.h>
#include <characters/HeldCopyComponent.h>
#include <core/SessionIds.h>

namespace
{
ActionEvent KillMoveOn(uint32_t aTarget)
{
    ActionEvent kill;
    kill.ActionId = 0x13005;
    kill.EventName = "pa_KillMoveI";
    kill.TargetEventName = "KillMoveI";
    kill.TargetId = aTarget;
    return kill;
}

// The fake as the bridge sync code holds (FakeEngine::Own is a player's own state).
const IActorIdentity& Side(const FakeEngine& acEngine)
{
    return static_cast<const IActorBridge&>(acEngine);
}

// A host guard and a guest's copy of it.
struct GuardPair
{
    Party party;
    FakeEngine& host;
    FakeEngine& guest;
    uint32_t guard = 0;
    uint32_t copy = 0;

    explicit GuardPair(size_t aGuests = 1)
        : party(aGuests, SmokeWorld)
        , host(Party::Engine(party.Host()))
        , guest(Party::Engine(party.Guest()))
    {
        party.As(party.Host(), [&] { guard = host.LoadNpc(kGuard, kSmoke, {30.f, 40.f, 0.f}); });
        party.Until([&] { return guest.CopiesOf(kGuard).size() == 1 && PlayerCopy(host) != 0; }, "each game has the other's actors");
        copy = guest.CopiesOf(kGuard)[0];
    }

    void GuestSwings()
    {
        party.As(party.Guest(), [&] { REQUIRE(guest.PerformAnimation(FakeEngine::kPlayer, KillMoveOn(copy))); });
    }
    // The host's game plays the guest's pair with its own guard: still the host's, a copy on the guest's.
    void Paired()
    {
        party.Until([&] { return host.Actors.at(guard).InPair && host.Actors.at(PlayerCopy(host)).InPair; },
                    "the host's game plays the pair, its own guard in it");
        CHECK_FALSE(host.Actors.at(guard).Copy);
        CHECK(guest.Actors.at(copy).Copy);
    }
    // A clip's end on one game, both halves.
    static void EndClips(FakeEngine& aEngine, uint32_t aAttacker, uint32_t aVictim)
    {
        for (const uint32_t cHalf : {aAttacker, aVictim})
        {
            aEngine.EndKillMove(cHalf);
            aEngine.StopPairClip(cHalf);
        }
    }
};
} // namespace

SCENARIO("A guest's kill move on a host NPC plays on the host's game with its own NPC, which dies there at its blow, for the guest's player",
         "[combat][kill-move][pair-hold]")
{
    // Skyrim (kill-moves.md, "The path"): KillActorHandler (42838) queues the kill with the pair's partner as killer
    // (37316 records it at +0x108); KillImpl (37896) runs it a frame on, on the victim's own game. A copy holds a
    // deferred kill, so its clip's kill only counts (38617): the game holding the host's hold runs that kill itself
    // (duo, 2026-12-09: held for its owner's death, the guest's victim stood frozen 0.36 s at the blow).
    GuardPair pair(2);
    FakeEngine& other = Party::Engine(pair.party.Guest(1));
    pair.party.Until([&] { return other.CopiesOf(kGuard).size() == 1 && PlayerCopy(other) != 0; }, "the second guest has the guard and the first guest");
    const uint32_t cOtherCopy = other.CopiesOf(kGuard)[0];
    pair.GuestSwings();
    CHECK(pair.guest.Actors.at(pair.copy).InKillMove);
    pair.Paired();
    CHECK(pair.host.CollapsedPairs + pair.guest.CollapsedPairs == 0);

    // The guest's clip's blow: it holds the hold, so its copy of the guard dies there, a frame on, for nobody here
    // (the guest's kill is credited by the host's death).
    pair.party.As(pair.party.Guest(), [&] { pair.guest.ClipKillActor(pair.copy); });
    pair.party.Frame();
    CHECK(pair.guest.IsActorDead(pair.copy));
    CHECK_FALSE(pair.guest.PoseHeld(pair.copy));
    CHECK(pair.guest.Actors.at(pair.copy).KilledBy == 0);
    // No hold of the second guest's: its copy holds its pose at its blow for its owner's death.
    pair.party.As(pair.party.Guest(1), [&] { other.ClipKillActor(cOtherCopy); });
    pair.party.Frame();
    CHECK_FALSE(other.IsActorDead(cOtherCopy));
    CHECK(other.PoseHeld(cOtherCopy));
    // The host's guard dies by the guest's word, before its own clip's blow, by the guest's player.
    pair.party.Until([&] { return pair.host.IsActorDead(pair.guard); }, "the host's guard dies by the holder's word");
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == PlayerCopy(pair.host));
    pair.party.Until([&] { return pair.guest.IsActorDead(pair.copy); }, "the guest's guard dies with its owner's");
    pair.party.Until([&] { return other.IsActorDead(cOtherCopy); }, "the second guest's guard dies too");
    uint32_t guestPlayer = 0;
    pair.party.As(pair.party.Guest(), [&] { guestPlayer = *Utils::GetSessionIdByFormId(FakeEngine::kPlayer); });
    pair.party.As(pair.party.Guest(1), [&] { CHECK(other.Actors.at(cOtherCopy).KilledBy == Utils::GetFormIdBySessionId(guestPlayer)); });
    CHECK_FALSE(pair.host.Actors.at(pair.guard).Copy);
    CHECK(pair.guest.Actors.at(pair.copy).Copy);
}

SCENARIO("The host's NPC whose own pair broke dies at once at the guest's word", "[combat][kill-move][pair-hold]")
{
    // The host's pair can fail where the guest's played (its mark blocked there): the approved victim dies at once at
    // the attacker's word without waiting for its own half or the hold's end.
    GuardPair pair;
    pair.GuestSwings();
    pair.Paired();
    pair.party.As(pair.party.Host(), [&] { GuardPair::EndClips(pair.host, PlayerCopy(pair.host), pair.guard); });
    pair.party.As(pair.party.Guest(), [&] { pair.guest.ClipKillActor(pair.copy); });
    pair.party.Frame();
    REQUIRE(pair.guest.IsActorDead(pair.copy));
    pair.party.Until([&] { return pair.host.IsActorDead(pair.guard); }, "the host's guard dies at once at the holder's word");
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == PlayerCopy(pair.host));
    CHECK(pair.guest.IsActorDead(pair.copy));
    // Permission lasts with the move: gone once the attacker leaves its clip.
    CHECK(pair.guest.Actors.at(pair.copy).DiesByClip);
    pair.party.As(pair.party.Guest(), [&] { GuardPair::EndClips(pair.guest, FakeEngine::kPlayer, pair.copy); });
    pair.party.Until([&] { return !pair.guest.Actors.at(pair.copy).DiesByClip; }, "the permission is cleared once the move is over");
}

SCENARIO("A guest's kill move's victim falls as the guest's physics drops it, on the host's game too", "[combat][kill-move][pair-hold][physics]")
{
    // Skyrim (duo, 2026-12-09, 4 of 18 kill moves): the guest's copy fell at its blow, the host's guard up to 0.9 s
    // later; the host's frames then put the guest's whole ragdoll back on the host's (jumps of 25 to 88 units).
    GuardPair pair;
    constexpr uint8_t cBones = 4;
    uint32_t session = 0;
    pair.party.As(pair.party.Host(), [&] { session = *Utils::GetSessionIdByFormId(pair.guard); });
    for (uint8_t i = 0; i < cBones; ++i)
    {
        FakeEngine::Body bone;
        bone.Flight.Body.Position = {30.f, 40.f, 40.f + 20.f * static_cast<float>(i)};
        bone.RagdollOf = pair.guard;
        pair.host.Bodies[{.Actor = pair.guard, .Index = i}] = bone;
        bone.RagdollOf = pair.copy;
        pair.guest.Bodies[{.Actor = session, .Index = i}] = bone;
    }
    const auto cHostBone = [&](uint8_t aIndex) -> FakeEngine::Body& { return pair.host.Bodies.at({.Actor = pair.guard, .Index = aIndex}); };
    const auto cCopyBone = [&](uint8_t aIndex) -> FakeEngine::Body& { return pair.guest.Bodies.at({.Actor = session, .Index = aIndex}); };
    pair.GuestSwings();
    pair.Paired();
    pair.party.As(pair.party.Guest(), [&] { pair.guest.ClipKillActor(pair.copy); });
    pair.party.Frame();
    REQUIRE(pair.guest.IsActorDead(pair.copy));

    // The guest's physics drops its copy 60 units along x over a second.
    const glm::vec3 cFall{60.f, 0.f, 0.f};
    std::vector<glm::vec3> starts;
    starts.reserve(cBones);
    for (uint8_t i = 0; i < cBones; ++i)
        starts.push_back(cCopyBone(i).Flight.Body.Position);
    for (int frame = 1; frame <= 60; ++frame)
    {
        for (uint8_t i = 0; i < cBones; ++i)
        {
            auto& bone = cCopyBone(i);
            bone.Awake = true;
            bone.Flight.Resting = false;
            bone.Flight.Body.Position = starts[i] + cFall * (static_cast<float>(frame) / 60.f);
            bone.Flight.Body.LinearVelocity = {};
        }
        // Its clip is over mid-fall: the kill move lets its hold go.
        if (frame == 30)
            pair.party.As(pair.party.Guest(), [&] { GuardPair::EndClips(pair.guest, FakeEngine::kPlayer, pair.copy); });
        pair.party.Frame();
    }
    CHECK(pair.host.IsActorDead(pair.guard));
    // The attacker left its animation at frame 30, so the move and its hold are already over while the ragdoll claim finishes the fall.
    CHECK_FALSE(pair.guest.Actors.at(pair.copy).DiesByClip);
    const auto cWhere = [&] {
        return std::format("host's bone 0 at x {:.1f} {}, guest's at x {:.1f} {}", cHostBone(0).Flight.Body.Position.x,
                           cHostBone(0).Awake ? "awake" : "asleep", cCopyBone(0).Flight.Body.Position.x, cCopyBone(0).Awake ? "awake" : "asleep");
    };
    pair.party.Until([&] {
        for (uint8_t i = 0; i < cBones; ++i)
            if (cCopyBone(i).Awake || cHostBone(i).Awake ||
                glm::distance(cHostBone(i).Flight.Body.Position, cCopyBone(i).Flight.Body.Position) >= FakeEngine::kRagdollNear)
                return false;
        return true;
    }, "the host's guard lies where the guest's fell", cWhere);
    INFO(cWhere());
    // Where the guest's own physics left it: never pulled back to the host's.
    CHECK(glm::distance(cCopyBone(0).Flight.Body.Position, starts[0] + cFall) < 5.f);
}

SCENARIO("The host's NPC plays a guest's kill move though the guest's copy is still on an earlier step", "[combat][kill-move][pair-hold]")
{
    // Skyrim (duo, kill-moves-by-weapon, 2026-12-05): the attacker's copy was still loading an earlier swing's clip as
    // the pair's action arrived; the pair must still play once it gets there.
    GuardPair pair;
    pair.host.ClipFiles["attackStart"] = "Attacking";
    pair.host.ClipLoadFrames = 10;
    ActionEvent swing;
    swing.ActionId = 0x13005;
    swing.EventName = "attackStart";
    pair.party.As(pair.party.Guest(), [&] { REQUIRE(pair.guest.PerformAnimation(FakeEngine::kPlayer, swing)); });
    pair.GuestSwings();
    pair.Paired();
}

SCENARIO("A kill move whose clip ends in the update of its blow drops its victim there, its copies after", "[combat][kill-move][pair-hold]")
{
    // Skyrim (duo, pa_KillMoveI on a bandit, 2026-11-22): the victim's clip sent PairEnd, KillMoveEnd and KillActor in one
    // update. Its kill is a task (QueueKill 37316), run a frame on (37896), on its own game.
    GuardPair pair;
    for (FakeEngine* pEngine : {&pair.host, &pair.guest})
        pEngine->Graph = FakeGraphRules{};
    pair.GuestSwings();
    pair.Paired();
    const uint64_t cBlow = pair.party.Host().GetTick();
    pair.party.As(pair.party.Guest(), [&] { pair.guest.ClipEndsAtBlow(pair.copy); });
    pair.party.As(pair.party.Host(), [&] { pair.host.ClipEndsAtBlow(pair.guard); });
    pair.party.Frame();
    CHECK(pair.host.IsActorDead(pair.guard));
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == PlayerCopy(pair.host));
    pair.party.Until([&] { return pair.guest.IsActorDead(pair.copy); }, "the guest's guard dies with its owner's");
    INFO("the guest's guard died " << pair.party.Host().GetTick() - cBlow << " ms after the blow");
    CHECK(pair.party.Host().GetTick() - cBlow < ReplayState::cPoseHoldMs / 3);
}

SCENARIO("Each kill move drops its victim at its clip's blow on every game, whoever swings", "[combat][kill-move][pair-hold][kill-move-table]")
{
    // Skyrim (duo, kill_move_on on a bandit and a wolf, 2026-11-22; kill-moves.md, "By weapon"): the pairs each
    // weapon picked. A person's victim clip sends PairEnd, KillMoveEnd and KillActor in one update; a wolf's sends
    // KillActor first and ends updates later.
    struct Move
    {
        const char* Event;
        const char* TargetEvent;
        bool EndsAtBlow;
    };
    const Move cMove = GENERATE(Move{"pa_KillMoveI", "KillMoveI", true}, Move{"pa_KillMoveD", "KillMoveD", true},
                                Move{"pa_KillMoveShortA", "KillMoveShortA", true}, Move{"pa_KillMove1HMBackStab", "KillMove1HMBackStab", true},
                                Move{"pa_KillMove1HMGrappleStab", "KillMove1HMGrappleStab", true},
                                Move{"pa_KillMove2HM3Slash", "KillMove2HM3Slash", true}, Move{"pa_KillMove2HWChopKick", "KillMove2HWChopKick", true},
                                Move{"pa_KillMoveH2HBodySlam", "KillMoveH2HBodySlam", true}, Move{"pa_KillMove1HMWolfA", "KillMove1HMWolfA", false});
    const bool cGuestSwings = GENERATE(true, false);
    INFO(cMove.Event << (cGuestSwings ? ", the guest's" : ", the host's"));
    GuardPair pair;
    for (FakeEngine* pEngine : {&pair.host, &pair.guest})
        pEngine->Graph = FakeGraphRules{};
    auto swing = [&](uint32_t aTarget) {
        ActionEvent kill = KillMoveOn(aTarget);
        kill.EventName = cMove.Event;
        kill.TargetEventName = cMove.TargetEvent;
        return kill;
    };
    auto blow = [&](FakeEngine& aEngine, uint32_t aVictim) {
        if (cMove.EndsAtBlow)
            return aEngine.ClipEndsAtBlow(aVictim);
        aEngine.ClipKillActor(aVictim);
    };
    uint64_t at = 0;
    if (cGuestSwings)
    {
        pair.party.As(pair.party.Guest(), [&] { REQUIRE(pair.guest.PerformAnimation(FakeEngine::kPlayer, swing(pair.copy))); });
        pair.Paired();
        at = pair.party.Host().GetTick();
        pair.party.As(pair.party.Guest(), [&] { blow(pair.guest, pair.copy); });
        pair.party.As(pair.party.Host(), [&] { blow(pair.host, pair.guard); });
    }
    else
    {
        pair.party.As(pair.party.Host(), [&] { REQUIRE(pair.host.PerformAnimation(FakeEngine::kPlayer, swing(pair.guard))); });
        pair.party.Until([&] { return pair.guest.Actors.at(pair.copy).InKillMove; }, "the guest's copy of the guard is in the kill move");
        CHECK_FALSE(pair.host.Actors.at(pair.guard).Copy); // both the host's: no hold
        at = pair.party.Host().GetTick();
        pair.party.As(pair.party.Host(), [&] { blow(pair.host, pair.guard); });
    }
    // Its own game, the host's, kills it at its blow (the kill task, a frame on).
    pair.party.Frame();
    CHECK(pair.host.IsActorDead(pair.guard));
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == (cGuestSwings ? PlayerCopy(pair.host) : FakeEngine::kPlayer));
    pair.party.Until([&] { return pair.guest.IsActorDead(pair.copy); }, "the guest's guard dies with it");
    CHECK(pair.party.Host().GetTick() - at < ReplayState::cPoseHoldMs / 3);
    CHECK((pair.guest.Actors.at(pair.copy).Copy && !pair.host.Actors.at(pair.guard).Copy));
    // Nobody is left in the pair: the swinger's own clip ends, and its copy's with it.
    FakeEngine& swinger = cGuestSwings ? pair.guest : pair.host;
    FakeEngine& watcher = cGuestSwings ? pair.host : pair.guest;
    pair.party.As(cGuestSwings ? pair.party.Guest() : pair.party.Host(), [&] {
        swinger.EndKillMove(FakeEngine::kPlayer);
        swinger.StopPairClip(FakeEngine::kPlayer);
    });
    // The host's game played the guest's pair in an instance of its own: that clip ends there too.
    if (cGuestSwings)
        pair.party.As(pair.party.Host(), [&] { GuardPair::EndClips(pair.host, PlayerCopy(pair.host), pair.guard); });
    pair.party.Until([&] { return !watcher.Actors.at(PlayerCopy(watcher)).InKillMove; }, "the swinger's copy leaves the kill move");
    for (FakeEngine const* pEngine : {&pair.host, &pair.guest})
        for (const auto& [cId, actor] : pEngine->Actors)
        {
            INFO(pEngine->Name << " " << std::hex << cId);
            CHECK_FALSE(actor.InKillMove);
            CHECK_FALSE(pEngine->PoseHeld(cId));
        }
}

SCENARIO("A host NPC whose pair with a guest did not kill it can still die", "[combat][kill-move][pair-hold]")
{
    GuardPair pair;
    pair.GuestSwings();
    pair.Paired();
    pair.party.As(pair.party.Guest(), [&] { GuardPair::EndClips(pair.guest, FakeEngine::kPlayer, pair.copy); });
    pair.party.As(pair.party.Host(), [&] { GuardPair::EndClips(pair.host, PlayerCopy(pair.host), pair.guard); });
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).InKillMove; }, "the host's clip of the pair is over");
    CHECK_FALSE(pair.host.IsActorDead(pair.guard));
    pair.party.As(pair.party.Host(), [&] { pair.host.Hit(pair.guard, 1000.f); });
    CHECK(pair.host.IsActorDead(pair.guard));
}

SCENARIO("A pair half whose graph stops never reaches its clip's end, until it steps again", "[combat][kill-move][pair-hold]")
{
    // kill-moves.md, "A partner whose graph stops": 41466 gates its graph, and its end event (42871 -> 38614) never came.
    GuardPair pair;
    pair.GuestSwings();
    pair.Paired();
    pair.host.Actors.at(pair.guard).GraphUpdating = false;
    pair.party.Run(8000); // past its clip's length
    CHECK(pair.host.Actors.at(pair.guard).InKillMove);
    pair.host.Actors.at(pair.guard).GraphUpdating = true;
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).InKillMove; }, "stepping again, its clip ends");
}

SCENARIO("Two guests' kill moves on one NPC: the host's first hold plays, the other ends with no blow", "[combat][kill-move][pair-hold]")
{
    GuardPair pair(2);
    FakeEngine& other = Party::Engine(pair.party.Guest(1));
    pair.party.Until([&] { return other.CopiesOf(kGuard).size() == 1; }, "the second guest has the guard");
    const uint32_t cOtherCopy = other.CopiesOf(kGuard)[0];
    pair.GuestSwings();
    pair.party.As(pair.party.Guest(1), [&] { REQUIRE(other.PerformAnimation(FakeEngine::kPlayer, KillMoveOn(cOtherCopy))); });
    pair.Paired();
    pair.party.Until([&] { return !other.Actors.at(FakeEngine::kPlayer).InKillMove; }, "the refused guest's pair ends");
    CHECK(other.Actors.at(cOtherCopy).Copy);
    CHECK(other.PlainSwings == 0);
    CHECK_FALSE(other.IsActorDead(cOtherCopy));
    CHECK_FALSE(pair.host.IsActorDead(pair.guard));
    // Its clip's blow, were it still to come, is dropped.
    const float cHealth = pair.guest.GetActorValue(pair.copy, FakeEngine::kHealth);
    pair.party.As(pair.party.Guest(1), [&] { other.Strikes(FakeEngine::kPlayer, cOtherCopy, 30.f); });
    int frames = 0;
    pair.party.Until([&] { return ++frames > 60; }, "a moment passes");
    CHECK(pair.guest.GetActorValue(pair.copy, FakeEngine::kHealth) == cHealth);
    CHECK(pair.guest.Actors.at(FakeEngine::kPlayer).InKillMove); // the first pair plays on
}

SCENARIO("A refused kill move is not entered on the victim's game", "[combat][kill-move][pair-hold]")
{
    // Two copies on their streams enter a pair at its action (39004's EnterKillMove on each, AnimationSystem): a
    // refused one would leave the watching game's NPC in a kill move with the loser as its killer.
    GuardPair pair(2);
    FakeEngine& other = Party::Engine(pair.party.Guest(1));
    pair.party.Until([&] { return other.CopiesOf(kGuard).size() == 1; }, "the second guest has the guard");
    const uint32_t cOtherCopy = other.CopiesOf(kGuard)[0];
    for (FakeEngine* pEngine : {&pair.host, &pair.guest, &other})
        pEngine->Graph = FakeGraphRules{};
    pair.party.As(pair.party.Guest(), [&] { pair.guest.Actors.at(FakeEngine::kPlayer).GraphState = "Standing"; });
    pair.party.As(pair.party.Guest(1), [&] { other.Actors.at(FakeEngine::kPlayer).GraphState = "Standing"; });
    pair.party.Until([&] { return PlayerCopy(pair.host, 1) != 0; }, "the host's game has both guests' players");
    const uint32_t cCopies[] = {PlayerCopy(pair.host), PlayerCopy(pair.host, 1)};
    for (const uint32_t cCopy : cCopies)
    {
        pair.host.Actors.at(cCopy).GraphState = "Standing";
        pair.party.Until([&] { return pair.party.Host().GetGraphStreams().OnStream(cCopy); }, "the host's copy is on its owner's stream");
    }

    // The host's game plays the first guest's pair with its guard; the second guest's is refused.
    pair.GuestSwings();
    pair.party.Until([&] { return std::ranges::any_of(cCopies, [&](uint32_t aCopy) { return pair.host.Actors.at(aCopy).InPair; }); },
                     "the host's game plays the first guest's pair");
    const uint32_t otherOnHost = pair.host.Actors.at(cCopies[0]).InPair ? cCopies[1] : cCopies[0];
    pair.party.As(pair.party.Guest(1), [&] { REQUIRE(other.PerformAnimation(FakeEngine::kPlayer, KillMoveOn(cOtherCopy))); });
    pair.party.Until([&] { return pair.host.GetActorLatestAnimation(otherOnHost).EventName == "pa_KillMoveI"; }, "the host's copy reached the refused kill move");
    CHECK_FALSE(pair.host.Actors.at(otherOnHost).InKillMove);
    CHECK(pair.host.Actors.at(pair.guard).Killer != otherOnHost);
}

SCENARIO("A guest's kill move on a host NPC with its AI off is refused: the guest ends its pair and swings plainly",
         "[combat][kill-move][pair-hold]")
{
    // Skyrim (duo, frozen-wolf-kill-move, 2026-11-18): a wolf whose graph does not run (kProcessMe clear) never ends a
    // pair; held in the kill move, it refused every later hit. The engine's own fallback for a refused pair is the
    // same action with no target (PlayerControls 42350, read).
    GuardPair pair;
    pair.party.As(pair.party.Host(), [&] { pair.host.Actors.at(pair.guard).ProcessMe = false; });
    pair.GuestSwings();
    pair.party.Until([&] { return pair.guest.PlainSwings == 1; }, "the guest's player swings plainly");
    CHECK_FALSE(pair.guest.Actors.at(FakeEngine::kPlayer).InKillMove);
    CHECK(pair.guest.Actors.at(pair.copy).Copy);
    CHECK_FALSE(pair.host.Actors.at(pair.guard).Copy);
    pair.party.Until([&] { return pair.host.GetActorLatestAnimation(PlayerCopy(pair.host)).EventName == FakeEngine::kPlainSwing; },
                     "the host's copy of the guest swings too");
    CHECK_FALSE(pair.host.Actors.at(pair.guard).InKillMove);

    // The plain swing's blow lands as any hit: the host's game applies it.
    pair.party.As(pair.party.Guest(), [&] { pair.guest.Strikes(FakeEngine::kPlayer, pair.copy, pair.host.GetActorValue(pair.guard, FakeEngine::kHealth)); });
    pair.party.Until([&] { return pair.host.IsActorDead(pair.guard); }, "the host's NPC dies of the guest's blow");
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == PlayerCopy(pair.host));
}

SCENARIO("A guest leaving mid kill move leaves the host's NPC alive and out of the pair", "[combat][kill-move][pair-hold]")
{
    GuardPair pair;
    pair.GuestSwings();
    pair.Paired();
    pair.party.Leave(pair.party.Guest());
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).InKillMove; }, "the guard leaves the kill move");
    CHECK_FALSE(pair.host.IsActorDead(pair.guard));
    pair.party.As(pair.party.Host(), [&] { pair.host.Hit(pair.guard, 1000.f); });
    CHECK(pair.host.IsActorDead(pair.guard));
}

SCENARIO("A guest's kill move whose clip kills at its end, with no KillActor, still kills the host's NPC", "[combat][kill-move][pair-hold]")
{
    // Skyrim (38614, read by the PR #85 review): KillMoveEnd QueueKills the victim by its recorded killer (+0x108), with
    // no KillActor event (42838). On its own game, the host's, that kill runs a frame on.
    GuardPair pair;
    pair.GuestSwings();
    pair.Paired();
    pair.party.As(pair.party.Host(), [&] {
        pair.host.Actors.at(pair.guard).KillQueued = true; // 38614's QueueKill, its killer the guest's player's copy (38613)
        GuardPair::EndClips(pair.host, PlayerCopy(pair.host), pair.guard);
    });
    pair.party.Until([&] { return pair.host.IsActorDead(pair.guard); }, "the host's guard dies");
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == PlayerCopy(pair.host));
    pair.party.Until([&] { return pair.guest.IsActorDead(pair.copy); }, "the guest's guard dies with its owner's");
}

SCENARIO("A hold gives back only what its own hold holds, and a second ask for held actors is refused", "[combat][kill-move][pair-hold][hold]")
{
    // Review of PR 229: a second ask for the same pair got no answer from the host and stayed pending, and letting a
    // hold go released whatever hold its actors were in by then. A feature asks once for what it keeps.
    GuardPair pair;
    World& guest = pair.party.Guest();
    auto& holds = guest.ctx().at<HoldService>();
    uint32_t guardId = 0;
    Hold first, second;
    pair.party.As(guest, [&] {
        guardId = *Utils::GetSessionIdByFormId(pair.copy);
        const auto cPlayer = Side(pair.guest).Own(FakeEngine::kPlayer);
        REQUIRE(cPlayer);
        first = holds.Ask(0xFF, *cPlayer, 1, {{guardId, true}});
        second = holds.Ask(0xFF, *cPlayer, 2, {{guardId, true}});
    });
    CHECK(first.GetState() == Hold::State::kPending);
    pair.party.Until([&] { return first.GetState() == Hold::State::kHeld && second.GetState() == Hold::State::kRefused; },
                     "the host grants the first and refuses the second");
    pair.party.As(guest, [&] { second = {}; }); // a refused hold dropped lets nothing go
    pair.party.Run(200);
    CHECK(first.GetState() == Hold::State::kHeld);
    CHECK(!pair.guest.Actors.at(pair.guard).Copy); // the guard is the guest's own

    // Told of its own hold again (the live holds, sent to a game that travelled): still its own.
    pair.party.As(guest, [&] {
        NotifyHold again;
        again.HoldId = 1;
        again.Kind = 0xFF;
        again.ForId = *Utils::GetSessionIdByFormId(FakeEngine::kPlayer);
        again.Tick = 1;
        again.Members = {{guardId, true}};
        guest.GetDispatcher().trigger(again);
    });
    CHECK(first.GetState() == Hold::State::kHeld);
    CHECK(!pair.guest.Actors.at(pair.guard).Copy);

    // Let go: the guard is the host's again, and the same pair can be asked for anew.
    pair.party.As(guest, [&] { first = {}; });
    pair.party.Until([&] { return pair.guest.Actors.at(pair.copy).Copy && !pair.host.Actors.at(pair.guard).Copy; }, "the guard is back with the host");
    pair.party.As(guest, [&] { second = holds.Ask(0xFF, *Side(pair.guest).Own(FakeEngine::kPlayer), 3, {{guardId, true}}); });
    pair.party.Until([&] { return second.GetState() == Hold::State::kHeld; }, "a new hold on the same pair is granted");

    // The guest leaves: what outlives the session reads ended, with nothing taken.
    pair.party.Leave(guest);
    CHECK(second.GetState() == Hold::State::kEnded);
    CHECK_FALSE((second.GetState() == Hold::State::kHeld));
}

SCENARIO("The bridge proves an actor's side from the engine's flag: owned, a copy, a held copy, none", "[combat][pair-hold][ownership]")
{
    GuardPair pair;
    // Owned with or without a session, a copy only of an actor that is here.
    CHECK(Side(pair.guest).Own(FakeEngine::kPlayer));
    CHECK_FALSE(Side(pair.guest).Copy(FakeEngine::kPlayer));
    CHECK(Side(pair.guest).Copy(pair.copy));
    CHECK_FALSE(Side(pair.guest).Own(pair.copy));
    CHECK(Side(pair.host).Own(pair.guard));
    CHECK_FALSE(Side(pair.guest).Own(0xDEAD));
    CHECK_FALSE(Side(pair.guest).Copy(0xDEAD));

    // Owned before it has a session id, with nothing to hold for.
    pair.party.As(pair.party.Guest(), [&] {
        const uint32_t cNew = pair.guest.LoadNpc(kGuard, kSmoke, {60.f, 40.f, 0.f});
        REQUIRE_FALSE(Utils::GetSessionIdByFormId(cNew));
        const auto cOwned = Side(pair.guest).Own(cNew);
        REQUIRE(cOwned);
        const uint32_t cGuardId = *Utils::GetSessionIdByFormId(pair.copy);
        CHECK(pair.party.Guest().ctx().at<HoldService>().Ask(0xFF, *cOwned, 1, {{cGuardId, true}}).GetState() ==
              Hold::State::kEnded);
    });

    // Taken by a hold, the sides swap in both games.
    Hold hold;
    pair.party.As(pair.party.Guest(), [&] {
        hold = pair.party.Guest().ctx().at<HoldService>().Ask(0xFF, *Side(pair.guest).Own(FakeEngine::kPlayer), 1,
                                                                   {{*Utils::GetSessionIdByFormId(pair.copy), true}});
    });
    pair.party.Until([&] { return (hold.GetState() == Hold::State::kHeld) && pair.host.Actors.at(pair.guard).Copy; }, "the guard is the guest's game's while the hold holds");
    CHECK(Side(pair.guest).Own(pair.copy));
    CHECK(Side(pair.host).Copy(pair.guard));
    CHECK(Side(pair.host).Copy(pair.guard)->FormId() == pair.guard);
}

SCENARIO("A hold holds exactly the actors it names: its own actor stays free for another", "[pair-hold][hold]")
{
    // A kill move locks its attacker by naming it (KillMoveService); a hold itself adds nothing.
    GuardPair pair;
    World& guest = pair.party.Guest();
    auto& holds = guest.ctx().at<HoldService>();
    uint32_t other = 0;
    pair.party.As(pair.party.Host(), [&] { other = pair.host.LoadNpc(kGuard, kSmoke, {60.f, 40.f, 0.f}); });
    pair.party.Until([&] { return pair.guest.CopiesOf(kGuard).size() == 2; }, "the guest has both guards");
    Hold first, second;
    pair.party.As(guest, [&] {
        const auto cPlayer = Side(pair.guest).Own(FakeEngine::kPlayer);
        REQUIRE(cPlayer);
        for (const uint32_t cCopy : pair.guest.CopiesOf(kGuard))
        {
            const uint32_t cId = *Utils::GetSessionIdByFormId(cCopy);
            (first.GetState() == Hold::State::kEnded ? first : second) = holds.Ask(0xFF, *cPlayer, cCopy, {{cId, true}});
        }
    });
    pair.party.Until([&] { return first.GetState() == Hold::State::kHeld && second.GetState() == Hold::State::kHeld; }, "both are granted");
    CHECK((first.GetState() == Hold::State::kHeld));
    CHECK((second.GetState() == Hold::State::kHeld));
    pair.party.Until([&] { return pair.host.Actors.at(pair.guard).Copy && pair.host.Actors.at(other).Copy; }, "both guards are the guest's");
}

SCENARIO("A hold asked again right after its last was let go is granted: the end goes first", "[pair-hold][hold]")
{
    // A hold's tick tells two asks of one actor apart, and letting go is one message ahead of the new ask.
    GuardPair pair;
    World& guest = pair.party.Guest();
    auto& holds = guest.ctx().at<HoldService>();
    uint32_t guardId = 0;
    Hold first, second;
    pair.party.As(guest, [&] {
        guardId = *Utils::GetSessionIdByFormId(pair.copy);
        first = holds.Ask(0xFF, *Side(pair.guest).Own(FakeEngine::kPlayer), 1, {{guardId, true}});
    });
    pair.party.Until([&] { return first.GetState() == Hold::State::kHeld; }, "the host grants the first");
    pair.party.As(guest, [&] {
        first = {};
        second = holds.Ask(0xFF, *Side(pair.guest).Own(FakeEngine::kPlayer), 2, {{guardId, true}});
    });
    pair.party.Until([&] { return second.GetState() != Hold::State::kPending; }, "the host answers the second");
    CHECK(second.GetState() == Hold::State::kHeld);
    pair.party.Until([&] { return pair.host.Actors.at(pair.guard).Copy; }, "the guard is the guest's game's again");
    pair.party.As(guest, [&] { second = {}; });
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).Copy; }, "let go, the guard is back with the host");
}

SCENARIO("A hold let go before the host's answer does not swallow a new ask", "[pair-hold][hold]")
{
    GuardPair pair;
    World& guest = pair.party.Guest();
    auto& holds = guest.ctx().at<HoldService>();
    Hold second;
    pair.party.As(guest, [&] {
        const uint32_t cGuardId = *Utils::GetSessionIdByFormId(pair.copy);
        const auto cPlayer = Side(pair.guest).Own(FakeEngine::kPlayer);
        (void)holds.Ask(0xFF, *cPlayer, 1, {{cGuardId, true}}); // let go at once, pending
        second = holds.Ask(0xFF, *cPlayer, 2, {{cGuardId, true}});
    });
    CHECK(second.GetState() == Hold::State::kPending);
    pair.party.Until([&] { return second.GetState() != Hold::State::kPending; }, "the host answers it");
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).Copy; }, "the guard is back with the host");
}

SCENARIO("A copy dying another way under a live kill-move hold is not reported by the kill move", "[combat][kill-move][pair-hold]")
{
    GuardPair pair;
    pair.GuestSwings();
    pair.Paired();
    // Killed directly (not by its kill-move clip): no ActorKillRequest is sent, so the host's guard lives on.
    pair.party.As(pair.party.Guest(), [&] { pair.guest.KillActor(pair.copy); });
    for (int i = 0; i < 10; ++i)
        pair.party.Frame();
    CHECK(pair.guest.IsActorDead(pair.copy));
    CHECK_FALSE(pair.host.IsActorDead(pair.guard));
}

SCENARIO("A kill move's blow on the victim's copy is dropped at its source, while a third party's hit still forwards", "[combat][kill-move][pair-hold]")
{
    GuardPair pair(2);
    FakeEngine& other = Party::Engine(pair.party.Guest(1));
    pair.party.Until([&] { return other.CopiesOf(kGuard).size() == 1; }, "the second guest has the guard");
    const uint32_t cOtherCopy = other.CopiesOf(kGuard)[0];
    pair.GuestSwings();
    pair.Paired();
    int attackerEvents = 0;
    int thirdPartyEvents = 0;
    struct Counter
    {
        int* Count{};
        void On(const HealthChangeEvent&) noexcept { ++*Count; }
    };
    Counter attackerCounter{&attackerEvents};
    Counter thirdPartyCounter{&thirdPartyEvents};
    pair.party.Guest().GetDispatcher().sink<HealthChangeEvent>().connect<&Counter::On>(&attackerCounter);
    pair.party.Guest(1).GetDispatcher().sink<HealthChangeEvent>().connect<&Counter::On>(&thirdPartyCounter);
    // The attacker's blow on the victim's copy in its kill move: dropped on the copy side, never forwarded.
    pair.party.As(pair.party.Guest(), [&] { pair.guest.Strikes(FakeEngine::kPlayer, pair.copy, 25.f); });
    pair.party.Frame();
    CHECK(attackerEvents == 0);
    // A third party's hit on the same copy still forwards.
    pair.party.As(pair.party.Guest(1), [&] { other.Strikes(FakeEngine::kPlayer, cOtherCopy, 10.f); });
    pair.party.Frame();
    CHECK(thirdPartyEvents == 1);
    pair.party.Guest().GetDispatcher().sink<HealthChangeEvent>().disconnect(&attackerCounter);
    pair.party.Guest(1).GetDispatcher().sink<HealthChangeEvent>().disconnect(&thirdPartyCounter);
}

SCENARIO("A watching game whose replay reaches a kill move before NotifyBusy plays the remembered pair once Busy arrives",
         "[combat][kill-move][busy]")
{
    GuardPair pair(2);
    World& watcherWorld = pair.party.Guest(1);
    FakeEngine& watcher = Party::Engine(watcherWorld);
    uint32_t attackerSession = 0;
    uint32_t guardSession = 0;
    uint32_t attackerOnWatcher = 0;
    pair.party.As(pair.party.Guest(), [&] { attackerSession = *Utils::GetSessionIdByFormId(FakeEngine::kPlayer); });
    pair.party.As(pair.party.Host(), [&] { guardSession = *Utils::GetSessionIdByFormId(pair.guard); });
    pair.party.Until(
        [&] {
            pair.party.As(watcherWorld, [&] { attackerOnWatcher = Utils::GetFormIdBySessionId(attackerSession); });
            return watcher.CopiesOf(kGuard).size() == 1 && attackerOnWatcher != 0;
        },
        "the watching game has both copies");
    const uint32_t cGuardOnWatcher = watcher.CopiesOf(kGuard)[0];

    // The watching game's replay reaches the kill move before NotifyBusy arrives: skipped, but remembered.
    const uint64_t cActionTick = watcherWorld.GetCopyClock().Now();
    pair.party.As(watcherWorld, [&] {
        const entt::entity cEntity = watcherWorld.GetActorIndex().BySession<RemoteAnimationComponent>(attackerSession);
        REQUIRE((cEntity != entt::null));
        ActionEvent kill = KillMoveOn(0);
        kill.Tick = cActionTick;
        kill.TargetActor = guardSession + 1;
        watcherWorld.get<RemoteAnimationComponent>(cEntity).TimePoints.push_back(kill);
    });
    pair.party.Until([&] { return watcher.GetActorLatestAnimation(attackerOnWatcher).EventName == "pa_KillMoveI"; },
                     "the watcher's replay reaches the pair start", {}, &watcherWorld);
    CHECK_FALSE(watcher.Actors.at(attackerOnWatcher).InKillMove);
    CHECK_FALSE(watcher.Actors.at(cGuardOnWatcher).InKillMove);

    // NotifyBusy then arrives for that tick: the watcher plays the remembered pair now.
    pair.party.As(watcherWorld, [&] {
        NotifyBusy busy;
        busy.Kind = Payloads::Busy::kKillMove;
        busy.Starter = attackerSession;
        busy.Partner = guardSession;
        busy.Tick = cActionTick;
        busy.Set = true;
        watcherWorld.GetDispatcher().trigger(busy);
    });
    pair.party.Until([&] { return watcher.Actors.at(attackerOnWatcher).InKillMove; },
                     "the watcher plays the remembered pair once Busy arrives", {}, &watcherWorld);
}

SCENARIO("A watching game plays no pair when the host refuses another guest's kill move", "[combat][kill-move][busy]")
{
    GuardPair pair(2);
    World& watcherWorld = pair.party.Guest(1);
    FakeEngine& watcher = Party::Engine(watcherWorld);
    uint32_t attackerSession = 0;
    uint32_t attackerOnWatcher = 0;
    pair.party.As(pair.party.Guest(), [&] { attackerSession = *Utils::GetSessionIdByFormId(FakeEngine::kPlayer); });
    pair.party.Until(
        [&] {
            pair.party.As(watcherWorld, [&] { attackerOnWatcher = Utils::GetFormIdBySessionId(attackerSession); });
            return watcher.CopiesOf(kGuard).size() == 1 && attackerOnWatcher != 0;
        },
        "the watching game has both copies");
    const uint32_t cGuardOnWatcher = watcher.CopiesOf(kGuard)[0];

    // Guard cannot pair: host refuses Guest(0) alone, never setting Busy; watcher sees the action and plays no pair.
    pair.party.As(pair.party.Host(), [&] { pair.host.Actors.at(pair.guard).ProcessMe = false; });
    pair.GuestSwings();
    pair.party.Until([&] { return pair.guest.PlainSwings == 1; }, "the attacker swings plainly after refusal");
    pair.party.Until([&] { return watcher.GetActorLatestAnimation(attackerOnWatcher).EventName == FakeEngine::kPlainSwing; },
                     "the watcher catches up past the refused kill move to the plain swing");
    CHECK_FALSE(watcher.Actors.at(attackerOnWatcher).InKillMove);
    CHECK_FALSE(watcher.Actors.at(cGuardOnWatcher).InKillMove);
}

SCENARIO("A host's kill move on its own guard asks for Busy so both copies enter the kill move on the guest", "[combat][kill-move][busy]")
{
    GuardPair pair;
    pair.party.Until([&] { return PlayerCopy(pair.guest) != 0; }, "the guest has the host's player copy");
    const uint32_t cHostCopy = PlayerCopy(pair.guest);

    pair.party.As(pair.party.Host(), [&] { REQUIRE(pair.host.PerformAnimation(FakeEngine::kPlayer, KillMoveOn(pair.guard))); });
    pair.party.Until([&] { return pair.guest.Actors.at(cHostCopy).InKillMove && pair.guest.Actors.at(pair.copy).InKillMove; },
                     "both copies enter the kill move together on the guest");
    CHECK(pair.guest.Actors.at(pair.copy).Killer == cHostCopy);
}
