// Kill moves as action claims (docs/design/one-simulator.md, piece 4b; docs/re/systems/kill-moves.md): the host's
// first claim holds, an NPC partner is its claimer's game's for the pair, and it dies there at its blow.
#include <animation/GraphStream.h>
#include "Fixtures.h"

#include <core/FormIdComponent.h>
#include <copy/HandOver/ClaimService.h>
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
    void Lent()
    {
        party.Until([&] { return !guest.Actors.at(copy).Copy && host.Actors.at(guard).Copy; },
                    "the guard is the guest's game's for the pair, a copy on the host");
    }
};
} // namespace

SCENARIO("A guest's kill move on a host NPC kills it on the guest's game at its blow, then on every game, for the guest's player",
         "[combat][kill-move][pair-claim]")
{
    // Skyrim (kill-moves.md, "The holder kills"): KillActorHandler (42838) queues the kill with the pair's partner as
    // killer (37316 records it at +0x108); KillImpl (37896) runs it a frame on. The victim is the guest's game's while
    // held: it dies there, as any actor a game owns, and its death goes out as an owner's.
    GuardPair pair(2);
    FakeEngine& other = Party::Engine(pair.party.Guest(1));
    pair.party.Until([&] { return other.CopiesOf(kGuard).size() == 1 && PlayerCopy(other) != 0; }, "the second guest has the guard and the first guest");
    const uint32_t cOtherCopy = other.CopiesOf(kGuard)[0];
    pair.GuestSwings();
    pair.Lent();
    CHECK(pair.guest.Actors.at(pair.copy).InKillMove);
    pair.party.Until([&] { return pair.host.Actors.at(pair.guard).InKillMove; }, "the host's copy of the guard is in the kill move, by its new owner's record");
    CHECK(pair.host.CollapsedPairs + pair.guest.CollapsedPairs == 0);
    // The host's copy of the guard has no stream to replay (its new owner gives no point in the instance, its half was
    // never sent): the host's game plays the pair itself, both copies in its instance.
    pair.party.Until([&] { return pair.host.Actors.at(pair.guard).InPair && pair.host.Actors.at(PlayerCopy(pair.host)).InPair; },
                     "the host's game plays the pair between its two copies");

    // The clip's KillActor on the guest's game: its kill task runs at the next frame, there, for the guest's player.
    pair.party.As(pair.party.Guest(), [&] { pair.guest.ClipKillActor(pair.copy); });
    pair.party.Frame();
    CHECK(pair.guest.IsActorDead(pair.copy));
    CHECK(pair.guest.Actors.at(pair.copy).KilledBy == FakeEngine::kPlayer);
    CHECK_FALSE(pair.guest.PoseHeld(pair.copy));
    // The host's copy dies by its owner's death, credited to the killer its own pair recorded: the guest's player.
    pair.party.Until([&] { return pair.host.IsActorDead(pair.guard); }, "the host's guard dies with its holder's");
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == PlayerCopy(pair.host));
    pair.party.Until([&] { return other.IsActorDead(cOtherCopy); }, "the second guest's guard dies too");
    uint32_t guestPlayer = 0;
    pair.party.As(pair.party.Guest(), [&] { guestPlayer = *Utils::GetSessionIdByFormId(FakeEngine::kPlayer); });
    pair.party.As(pair.party.Guest(1), [&] { CHECK(other.Actors.at(cOtherCopy).KilledBy == Utils::GetFormIdBySessionId(guestPlayer)); });
    // Given back dead: the host's again, a copy on the guest's game, and nobody killed it twice.
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).Copy && pair.guest.Actors.at(pair.copy).Copy; },
                     "the guard is the host's again");
    pair.party.As(pair.party.Host(), [&] { pair.host.ClipKillActor(pair.guard); });
    int frames = 0;
    pair.party.Until([&] { return ++frames > 30; }, "a moment passes");
    for (FakeEngine const* pEngine : {&pair.host, &pair.guest, &other})
        CHECK(pEngine->Actors.at(pEngine == &pair.host ? pair.guard : pEngine == &pair.guest ? pair.copy : cOtherCopy).Dead);
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == PlayerCopy(pair.host));
}

SCENARIO("The host's copy of a guest's kill move victim leaves its half to the pair, not alone", "[combat][kill-move][pair-claim]")
{
    // Skyrim (duo, kill-moves-by-weapon, 2026-12-05): taken by the guest's game, the bandit's latest action was its
    // half of the pair, which TakeOwnership sends to its copies. The host's copy replayed that half alone (bIsSynced,
    // no instance) while the attacker's copy was still on an earlier step, and the pa_KillMoveI was then refused on
    // it: the host never saw the blow.
    GuardPair pair;
    pair.host.ClipFiles["attackStart"] = "Attacking";
    pair.host.ClipLoadFrames = 10;
    ActionEvent swing;
    swing.ActionId = 0x13005;
    swing.EventName = "attackStart";
    pair.party.As(pair.party.Guest(), [&] { REQUIRE(pair.guest.PerformAnimation(FakeEngine::kPlayer, swing)); });
    pair.GuestSwings();
    pair.Lent();
    pair.party.Until([&] { return pair.host.Actors.at(pair.guard).InPair && pair.host.Actors.at(PlayerCopy(pair.host)).InPair; },
                     "the host's game plays the pair between its two copies");
}

SCENARIO("The host's copy of a guest's kill move victim takes its owner's move in the pair unplayed", "[combat][kill-move][pair-claim]")
{
    // Skyrim (duo, pa_KillMove2HM3Slash, 2026-12-05): the guest's bandit took a moveStart in its pair. The host's copy,
    // in the kill move by its record, loaded that action's variables (its owner's bIsSynced) while the attacker's copy
    // was still on an earlier step; the pa_KillMove2HM3Slash was then refused on it and the host never saw the blow.
    GuardPair pair;
    pair.host.ClipFiles["attackStart"] = "Attacking";
    pair.host.ClipLoadFrames = 10;
    ActionEvent swing;
    swing.ActionId = 0x13005;
    swing.EventName = "attackStart";
    pair.party.As(pair.party.Guest(), [&] { REQUIRE(pair.guest.PerformAnimation(FakeEngine::kPlayer, swing)); });
    pair.GuestSwings();
    pair.Lent();
    pair.party.Until([&] { return pair.host.Actors.at(pair.guard).InKillMove; }, "the host's copy of the guard is in the kill move, by its record");
    ActionEvent move;
    move.ActionId = 0x959F8;
    move.EventName = "moveStart";
    pair.host.ClipFiles["moveStart"] = "Moving"; // a file to load: asked for, it would hold the copy's queue
    pair.party.As(pair.party.Guest(), [&] { REQUIRE(pair.guest.PerformAnimation(pair.copy, move)); });
    pair.party.Until([&] { return pair.host.Actors.at(pair.guard).InPair && pair.host.Actors.at(PlayerCopy(pair.host)).InPair; },
                     "the host's game plays the pair between its two copies");
    CHECK(std::ranges::count(pair.host.ActionClipsAsked, "moveStart") == 0);
}

SCENARIO("A kill move whose clip ends in the update of its blow drops its victim there, the host's after", "[combat][kill-move][pair-claim]")
{
    // Skyrim (duo, pa_KillMoveI on a bandit, 2026-11-22): the victim's clip sent PairEnd, KillMoveEnd and KillActor in one
    // update. Its kill is a task (QueueKill 37316), run a frame on (37896): the pair is not done before it ran, so the
    // victim goes back dead, never as a living copy that would only count its kill (kill-moves.md).
    GuardPair pair;
    for (FakeEngine* pEngine : {&pair.host, &pair.guest})
        pEngine->Graph = FakeGraphRules{};
    pair.GuestSwings();
    pair.Lent();
    pair.party.Until([&] { return pair.host.Actors.at(pair.guard).InPair; }, "the host's game plays the pair");
    pair.party.Until([&] { return pair.party.Guest().GetGraphStreams().Updates(pair.copy).has_value(); }, "the guest's game records its guard");
    const uint64_t cBlow = pair.party.Host().GetTick();
    pair.party.As(pair.party.Guest(), [&] { pair.guest.ClipEndsAtBlow(pair.copy); });
    pair.party.As(pair.party.Host(), [&] { pair.host.ClipEndsAtBlow(pair.guard); });
    pair.party.Frame();
    CHECK(pair.guest.IsActorDead(pair.copy));
    CHECK_FALSE(pair.guest.Actors.at(pair.copy).Copy);
    pair.party.Until([&] { return pair.host.IsActorDead(pair.guard); }, "the host's guard dies with its holder's");
    INFO("the host's guard died " << pair.party.Host().GetTick() - cBlow << " ms after the blow");
    CHECK(pair.party.Host().GetTick() - cBlow < ReplayState::cPoseHoldMs / 3);
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == PlayerCopy(pair.host));
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).Copy && pair.guest.Actors.at(pair.copy).Copy; }, "the guard is the host's again, dead");
    CHECK(pair.guest.IsActorDead(pair.copy));
}

SCENARIO("Each kill move drops its victim at its clip's blow on every game, whoever swings", "[combat][kill-move][pair-claim][kill-move-table]")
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
        pair.Lent();
        pair.party.Until([&] { return pair.host.Actors.at(pair.guard).InPair; }, "the host's game plays the pair");
        pair.party.Until([&] { return pair.party.Guest().GetGraphStreams().Updates(pair.copy).has_value(); }, "the guest's game records its guard");
        at = pair.party.Host().GetTick();
        pair.party.As(pair.party.Guest(), [&] { blow(pair.guest, pair.copy); });
        pair.party.As(pair.party.Host(), [&] { blow(pair.host, pair.guard); });
    }
    else
    {
        pair.party.As(pair.party.Host(), [&] { REQUIRE(pair.host.PerformAnimation(FakeEngine::kPlayer, swing(pair.guard))); });
        pair.party.Until([&] { return pair.guest.Actors.at(pair.copy).InKillMove; }, "the guest's copy of the guard is in the kill move");
        CHECK_FALSE(pair.host.Actors.at(pair.guard).Copy); // both the host's: no claim
        at = pair.party.Host().GetTick();
        pair.party.As(pair.party.Host(), [&] { blow(pair.host, pair.guard); });
    }
    // The swinger's game kills it at its blow (the kill task, a frame on).
    pair.party.Frame();
    CHECK((cGuestSwings ? pair.guest.IsActorDead(pair.copy) : pair.host.IsActorDead(pair.guard)));
    pair.party.Until([&] { return pair.host.IsActorDead(pair.guard); }, "the host's guard dies");
    CHECK(pair.party.Host().GetTick() - at < ReplayState::cPoseHoldMs / 3);
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == (cGuestSwings ? PlayerCopy(pair.host) : FakeEngine::kPlayer));
    pair.party.Until([&] { return pair.guest.IsActorDead(pair.copy); }, "the guest's guard dies with it");
    pair.party.Until([&] { return pair.guest.Actors.at(pair.copy).Copy && !pair.host.Actors.at(pair.guard).Copy; }, "the guard is the host's");
    // Nobody is left in the pair: the swinger's own clip ends, and its copy's with it.
    FakeEngine& swinger = cGuestSwings ? pair.guest : pair.host;
    FakeEngine& watcher = cGuestSwings ? pair.host : pair.guest;
    pair.party.As(cGuestSwings ? pair.party.Guest() : pair.party.Host(), [&] {
        swinger.EndKillMove(FakeEngine::kPlayer);
        swinger.StopPairClip(FakeEngine::kPlayer);
    });
    // The host's game played the guest's pair in an instance of its own (two copies): that clip ends there too.
    if (cGuestSwings)
        pair.party.As(pair.party.Host(), [&] {
            for (const uint32_t cHalf : {PlayerCopy(pair.host), pair.guard})
            {
                pair.host.EndKillMove(cHalf);
                pair.host.StopPairClip(cHalf);
            }
        });
    pair.party.Until([&] { return !watcher.Actors.at(PlayerCopy(watcher)).InKillMove; }, "the swinger's copy leaves the kill move");
    for (FakeEngine const* pEngine : {&pair.host, &pair.guest})
        for (const auto& [cId, actor] : pEngine->Actors)
        {
            INFO(pEngine->Name << " " << std::hex << cId);
            CHECK_FALSE(actor.InKillMove);
            CHECK_FALSE(pEngine->PoseHeld(cId));
        }
}

SCENARIO("An NPC the host takes back from a pair that did not kill it can still die", "[combat][kill-move][pair-claim]")
{
    // Skyrim (kill-moves.md, read): a copy's scripted deferred kill (UpdateCopyAI) is ended by no engine path
    // (38618's callers all pass scripted 0), so it outlives the copy: taken back, every kill was only counted.
    GuardPair pair;
    pair.GuestSwings();
    pair.Lent();
    pair.party.As(pair.party.Guest(), [&] {
        for (const uint32_t cHalf : {FakeEngine::kPlayer, pair.copy})
        {
            pair.guest.EndKillMove(cHalf);
            pair.guest.StopPairClip(cHalf);
        }
    });
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).Copy && pair.guest.Actors.at(pair.copy).Copy; },
                     "the pair over, the guard is the host's again");
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).InKillMove; }, "the host's clip of the pair is over too");
    CHECK_FALSE(pair.host.IsActorDead(pair.guard));
    pair.party.As(pair.party.Host(), [&] { pair.host.Hit(pair.guard, 1000.f); });
    CHECK(pair.host.IsActorDead(pair.guard));
}

SCENARIO("A pair half whose graph stops never reaches its clip's end, until it steps again", "[combat][kill-move][pair-claim]")
{
    // kill-moves.md, "A partner whose graph stops": 41466 gates its graph, and its end event (42871 -> 38614) never came.
    GuardPair pair;
    pair.GuestSwings();
    pair.Lent();
    pair.party.Until([&] { return pair.host.Actors.at(pair.guard).InPair; }, "the host's game plays the pair");
    pair.host.Actors.at(pair.guard).GraphUpdating = false;
    pair.party.Run(8000); // past its clip's length
    CHECK(pair.host.Actors.at(pair.guard).InKillMove);
    pair.host.Actors.at(pair.guard).GraphUpdating = true;
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).InKillMove; }, "stepping again, its clip ends");
}

SCENARIO("Two guests' kill moves on one NPC: the host's first claim plays, the other ends with no blow", "[combat][kill-move][pair-claim]")
{
    GuardPair pair(2);
    FakeEngine& other = Party::Engine(pair.party.Guest(1));
    pair.party.Until([&] { return other.CopiesOf(kGuard).size() == 1; }, "the second guest has the guard");
    const uint32_t cOtherCopy = other.CopiesOf(kGuard)[0];
    pair.GuestSwings();
    pair.party.As(pair.party.Guest(1), [&] { REQUIRE(other.PerformAnimation(FakeEngine::kPlayer, KillMoveOn(cOtherCopy))); });
    pair.Lent();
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

SCENARIO("A refused kill move between two copies is not entered on the game watching it", "[combat][kill-move][pair-claim]")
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

    // The guard goes to the first guest's game; the host's game holds two copies for the refused pair.
    pair.GuestSwings();
    pair.Lent();
    pair.party.Until([&] { return std::ranges::any_of(cCopies, [&](uint32_t aCopy) { return pair.host.Actors.at(aCopy).InPair; }); },
                     "the host's game plays the first guest's pair");
    const uint32_t otherOnHost = pair.host.Actors.at(cCopies[0]).InPair ? cCopies[1] : cCopies[0];
    pair.party.As(pair.party.Guest(1), [&] { REQUIRE(other.PerformAnimation(FakeEngine::kPlayer, KillMoveOn(cOtherCopy))); });
    pair.party.Until([&] { return pair.host.GetActorLatestAnimation(otherOnHost).EventName == "pa_KillMoveI"; }, "the host's copy reached the refused kill move");
    CHECK_FALSE(pair.host.Actors.at(otherOnHost).InKillMove);
    CHECK(pair.host.Actors.at(pair.guard).Killer != otherOnHost);
}

SCENARIO("A guest's kill move on a host NPC with its AI off is refused: the guest ends its pair and swings plainly",
         "[combat][kill-move][pair-claim]")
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

SCENARIO("A guest leaving mid kill move gives the NPC back to the host alive", "[combat][kill-move][pair-claim]")
{
    GuardPair pair;
    pair.GuestSwings();
    pair.Lent();
    // The host's copy already counted its own clip's kill: the give-back's word (alive) holds, nothing queued (40036).
    pair.party.Until([&] { return pair.host.Actors.at(pair.guard).InPair; }, "the host's game plays the pair");
    pair.party.As(pair.party.Host(), [&] { pair.host.ClipKillActor(pair.guard); });
    pair.party.Leave(pair.party.Guest());
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).Copy; }, "the guard is the host's again");
    int frames = 0;
    pair.party.Until([&] { return ++frames > 30; }, "a moment passes");
    CHECK_FALSE(pair.host.IsActorDead(pair.guard));
}

SCENARIO("A guest's kill move whose clip kills at its end, with no KillActor, still kills the host's NPC", "[combat][kill-move][pair-claim]")
{
    // Skyrim (38614, read by the PR #85 review): KillMoveEnd QueueKills the victim by its recorded killer (+0x108), with
    // no KillActor event (42838). On the guest's game, its own now, that kill runs a frame on.
    GuardPair pair;
    pair.GuestSwings();
    pair.Lent();
    pair.party.As(pair.party.Guest(), [&] {
        pair.guest.Actors.at(pair.copy).KillQueued = true; // 38614's QueueKill, its killer the guest's player (38613)
        for (const uint32_t cHalf : {FakeEngine::kPlayer, pair.copy})
        {
            pair.guest.EndKillMove(cHalf);
            pair.guest.StopPairClip(cHalf);
        }
    });
    pair.party.Until([&] { return pair.host.IsActorDead(pair.guard); }, "the host's guard dies with its holder's");
    CHECK(pair.guest.Actors.at(pair.copy).KilledBy == FakeEngine::kPlayer);
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == PlayerCopy(pair.host));
}

SCENARIO("A guest's blow struck before the host's grant kills its victim as the guest's game takes it", "[combat][kill-move][pair-claim]")
{
    // Skyrim (40036, read): taken, the copy's scripted deferred kill ends; a kill its clip counted under it (37896 ->
    // 38617, a short clip's KillActor inside the claim's round trip) is queued for g_thePlayer, the guest's player.
    GuardPair pair;
    pair.GuestSwings();
    pair.party.As(pair.party.Guest(), [&] {
        REQUIRE(pair.guest.Actors.at(pair.copy).Copy);
        pair.guest.ClipKillActor(pair.copy);
    });
    pair.Lent();
    pair.party.Until([&] { return pair.guest.IsActorDead(pair.copy); }, "the guest's game runs the blow's kill");
    CHECK(pair.guest.Actors.at(pair.copy).KilledBy == FakeEngine::kPlayer);
    pair.party.Until([&] { return pair.host.IsActorDead(pair.guard); }, "the host's guard dies with its holder's");
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == PlayerCopy(pair.host));
}

SCENARIO("A kill move on the host player's summon is refused: no game would simulate it", "[combat][kill-move][pair-claim]")
{
    // A summon's copy is commanded by a player, and no game takes one over (CharacterService::TakeOwnership).
    GuardPair pair;
    SECTION("the host refuses it")
    {
        pair.party.As(pair.party.Host(), [&] { pair.host.Actors.at(pair.guard).Commander = FakeEngine::kPlayer; });
        pair.guest.Actors.at(pair.copy).Commander = FakeEngine::kPlayer;
        pair.GuestSwings();
        pair.party.Until([&] { return pair.guest.PlainSwings == 1; }, "the guest's player swings plainly");
    }
    SECTION("granted, the guest cannot take it: the pair ends and the NPC goes back")
    {
        pair.guest.Actors.at(pair.copy).Commander = FakeEngine::kPlayer;
        pair.GuestSwings();
        int frames = 0;
        pair.party.Until([&] { return ++frames > 30; }, "the claim's round trip");
        CHECK_FALSE(pair.guest.Actors.at(FakeEngine::kPlayer).InKillMove);
    }
    CHECK(pair.guest.Actors.at(pair.copy).Copy);
    CHECK_FALSE(pair.host.Actors.at(pair.guard).Copy);
}

SCENARIO("An NPC given back from a pair is placed exactly where the claimer's game left it", "[combat][kill-move][pair-claim][claims]")
{
    // A give-back carries its holder's placement, a horse's and a kill move's partner's alike (ActorGiveBack); the
    // host's game takes it there exactly (CharacterService::PlaceAt), a small move and a turn too (FollowOwner skips
    // those: under 64 units, same cell).
    GuardPair pair;
    pair.GuestSwings();
    pair.Lent();
    float there[3]{};
    pair.party.As(pair.party.Guest(), [&] {
        auto& guard = pair.guest.Actors.at(pair.copy);
        std::ranges::copy(guard.Position, there);
        there[0] += 30.f;
        std::ranges::copy(there, guard.Position);
        guard.Rotation[2] = 1.25f;
        for (const uint32_t cHalf : {FakeEngine::kPlayer, pair.copy})
        {
            pair.guest.EndKillMove(cHalf);
            pair.guest.StopPairClip(cHalf);
        }
    });
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).Copy; }, "the guard is the host's again");
    // Ours again: not a copy its owner left (that mark drops an actor from the next session at a disconnect).
    for (const auto cEntity : pair.party.Host().view<FormIdComponent>())
        if (pair.party.Host().get<FormIdComponent>(cEntity).Id == pair.guard)
            CHECK_FALSE(pair.party.Host().all_of<HeldCopyComponent>(cEntity));
    CHECK(pair.host.Actors.at(pair.guard).Position[0] == Approx(there[0]));
    CHECK(pair.host.Actors.at(pair.guard).Position[1] == Approx(there[1]));
    CHECK(pair.host.Actors.at(pair.guard).Rotation[2] == Approx(1.25f));
}

SCENARIO("A kill queued as the NPC's pair ends runs before it goes back", "[combat][kill-move][pair-claim][claims]")
{
    // Skyrim (37316, read): KillMoveEnd queues its kill on the task queue as it clears the kill move flag; a copy again
    // before that task ran would only count it (37896). The pair is not done while a kill is queued (PairDone).
    GuardPair pair;
    pair.GuestSwings();
    pair.Lent();
    pair.party.As(pair.party.Guest(), [&] {
        for (const uint32_t cHalf : {FakeEngine::kPlayer, pair.copy})
        {
            pair.guest.EndKillMove(cHalf);
            pair.guest.StopPairClip(cHalf);
        }
        pair.guest.Actors.at(pair.copy).KillQueued = true;
    });
    pair.party.Until([&] { return pair.host.IsActorDead(pair.guard); }, "the host's guard dies with its holder's");
    CHECK(pair.guest.Actors.at(pair.copy).KilledBy == FakeEngine::kPlayer);
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == PlayerCopy(pair.host));
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).Copy; }, "the guard is the host's again");
}

SCENARIO("A kill move's NPC the claimer's game lost before the host's answer goes straight back", "[combat][kill-move][pair-claim][claims]")
{
    // The guest's copy went (a cell change) between its claim and the grant: nobody would simulate the NPC.
    GuardPair pair;
    pair.GuestSwings();
    pair.party.As(pair.party.Guest(), [&] {
        for (const auto cEntity : pair.party.Guest().view<FormIdComponent>())
            if (pair.party.Guest().get<FormIdComponent>(cEntity).Id == pair.copy)
                pair.party.Guest().destroy(cEntity);
    });
    int frames = 0;
    pair.party.Until([&] { return ++frames > 90; }, "the claim's round trip and the take-back");
    CHECK_FALSE(pair.host.Actors.at(pair.guard).Copy);
}

SCENARIO("A lease gives back only what its own claim holds, and a repeat of a running one is no second lease", "[combat][kill-move][pair-claim][lease]")
{
    // Review of PR 229: a second borrow of the same pair got no answer from the host and stayed pending, and letting a
    // lease go released whatever claim its actors were in by then.
    GuardPair pair;
    World& guest = pair.party.Guest();
    auto& claims = guest.ctx().at<ClaimService>();
    uint32_t guardId = 0;
    Lease first, second;
    pair.party.As(guest, [&] {
        guardId = *Utils::GetSessionIdByFormId(pair.copy);
        const auto cPlayer = Side(pair.guest).Own(FakeEngine::kPlayer);
        REQUIRE(cPlayer);
        first = claims.Borrow(Payloads::Claim::kKillMove, *cPlayer, 1, {{guardId, true}});
        second = claims.Borrow(Payloads::Claim::kKillMove, *cPlayer, 2, {{guardId, true}});
    });
    CHECK(first.GetState() == Lease::State::kPending);
    CHECK(second.GetState() == Lease::State::kEnded);
    pair.party.Until([&] { return first.GetState() == Lease::State::kHeld; }, "the host grants the first");
    CHECK(first.Taken());
    CHECK(!pair.guest.Actors.at(pair.guard).Copy); // the guard is the guest's own

    // Let go: the guard is the host's again, and the same pair can be borrowed anew.
    pair.party.As(guest, [&] { first = {}; });
    pair.party.Until([&] { return pair.guest.Actors.at(pair.copy).Copy && !pair.host.Actors.at(pair.guard).Copy; }, "the guard is back with the host");
    pair.party.As(guest, [&] { second = claims.Borrow(Payloads::Claim::kKillMove, *Side(pair.guest).Own(FakeEngine::kPlayer), 3, {{guardId, true}}); });
    pair.party.Until([&] { return second.GetState() == Lease::State::kHeld; }, "a new lease on the same pair is granted");

    // The guest leaves: what outlives the session reads ended, with nothing taken.
    pair.party.Leave(guest);
    CHECK(second.GetState() == Lease::State::kEnded);
    CHECK_FALSE(second.Taken());
}

SCENARIO("The bridge proves an actor's side from the engine's flag: owned, a copy, a held copy, none", "[combat][pair-claim][ownership]")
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

    // Owned before it has a session id, with nothing to claim for.
    pair.party.As(pair.party.Guest(), [&] {
        const uint32_t cNew = pair.guest.LoadNpc(kGuard, kSmoke, {60.f, 40.f, 0.f});
        REQUIRE_FALSE(Utils::GetSessionIdByFormId(cNew));
        const auto cOwned = Side(pair.guest).Own(cNew);
        REQUIRE(cOwned);
        const uint32_t cGuardId = *Utils::GetSessionIdByFormId(pair.copy);
        CHECK(pair.party.Guest().ctx().at<ClaimService>().Borrow(Payloads::Claim::kKillMove, *cOwned, 1, {{cGuardId, true}}).GetState() ==
              Lease::State::kEnded);
    });

    // Taken for a pair, the sides swap in both games.
    pair.GuestSwings();
    pair.Lent();
    CHECK(Side(pair.guest).Own(pair.copy));
    CHECK(Side(pair.host).Copy(pair.guard));
    CHECK(Side(pair.host).Copy(pair.guard)->FormId() == pair.guard);
}

SCENARIO("A lease claims exactly the actors it names: its own actor stays free for another", "[pair-claim][lease]")
{
    // A kill move locks its attacker by naming it (KillMoveService); a lease itself adds nothing.
    GuardPair pair;
    World& guest = pair.party.Guest();
    auto& claims = guest.ctx().at<ClaimService>();
    uint32_t other = 0;
    pair.party.As(pair.party.Host(), [&] { other = pair.host.LoadNpc(kGuard, kSmoke, {60.f, 40.f, 0.f}); });
    pair.party.Until([&] { return pair.guest.CopiesOf(kGuard).size() == 2; }, "the guest has both guards");
    Lease first, second;
    pair.party.As(guest, [&] {
        const auto cPlayer = Side(pair.guest).Own(FakeEngine::kPlayer);
        REQUIRE(cPlayer);
        for (const uint32_t cCopy : pair.guest.CopiesOf(kGuard))
        {
            const uint32_t cId = *Utils::GetSessionIdByFormId(cCopy);
            (first.GetState() == Lease::State::kEnded ? first : second) = claims.Borrow(Payloads::Claim::kKillMove, *cPlayer, cCopy, {{cId, true}});
        }
    });
    pair.party.Until([&] { return first.GetState() == Lease::State::kHeld && second.GetState() == Lease::State::kHeld; }, "both are granted");
    CHECK(first.Taken());
    CHECK(second.Taken());
    pair.party.Until([&] { return pair.host.Actors.at(pair.guard).Copy && pair.host.Actors.at(other).Copy; }, "both guards are the guest's");
}

SCENARIO("A lease asked again while its last is still going back is answered", "[pair-claim][lease]")
{
    // A claim's tick tells two asks of one actor apart: the host answers the new one (its member still held or on its
    // way back: refused), where it once took it for the old one and answered nothing.
    GuardPair pair;
    World& guest = pair.party.Guest();
    auto& claims = guest.ctx().at<ClaimService>();
    uint32_t guardId = 0;
    Lease first, second;
    pair.party.As(guest, [&] {
        guardId = *Utils::GetSessionIdByFormId(pair.copy);
        first = claims.Borrow(Payloads::Claim::kKillMove, *Side(pair.guest).Own(FakeEngine::kPlayer), 1, {{guardId, true}});
    });
    pair.party.Until([&] { return first.GetState() == Lease::State::kHeld; }, "the host grants the first");
    pair.party.As(guest, [&] {
        first = {};
        second = claims.Borrow(Payloads::Claim::kKillMove, *Side(pair.guest).Own(FakeEngine::kPlayer), 2, {{guardId, true}});
    });
    pair.party.Until([&] { return second.GetState() != Lease::State::kPending; }, "the host answers the second");
    CHECK(second.GetState() == Lease::State::kRefused);
    CHECK(second.Refusal() == Payloads::Claim::kHeld);
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).Copy; }, "the first's guard is back with the host");
}

SCENARIO("A lease given back with its feature's message sends it first, after the next update", "[pair-claim][lease]")
{
    GuardPair pair;
    World& guest = pair.party.Guest();
    Lease lease;
    pair.party.As(guest, [&] {
        const uint32_t cGuardId = *Utils::GetSessionIdByFormId(pair.copy);
        lease = guest.ctx().at<ClaimService>().Borrow(Payloads::Claim::kKillMove, *Side(pair.guest).Own(FakeEngine::kPlayer), 1, {{cGuardId, true}});
    });
    pair.party.Until([&] { return lease.GetState() == Lease::State::kHeld; }, "the host grants it");
    pair.Lent();
    int sent = 0;
    bool backBefore = true;
    pair.party.As(guest, [&] {
        std::move(lease).Return([&] {
            ++sent;
            backBefore = !pair.host.Actors.at(pair.guard).Copy;
        });
    });
    CHECK(sent == 0); // its graph's next update first
    CHECK(lease.GetState() == Lease::State::kEnded);
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).Copy; }, "the guard is back with the host");
    CHECK(sent == 1);
    CHECK_FALSE(backBefore);
}

SCENARIO("A lease the host ended itself is let go with nothing sent", "[pair-claim][lease]")
{
    // A ride the host ends (its rider gone: NotifyDismount, then its own release) is not given back by its holder.
    GuardPair pair;
    World& guest = pair.party.Guest();
    Lease lease;
    pair.party.As(guest, [&] {
        const uint32_t cGuardId = *Utils::GetSessionIdByFormId(pair.copy);
        lease = guest.ctx().at<ClaimService>().Borrow(Payloads::Claim::kKillMove, *Side(pair.guest).Own(FakeEngine::kPlayer), 1, {{cGuardId, true}});
    });
    pair.party.Until([&] { return lease.GetState() == Lease::State::kHeld; }, "the host grants it");
    pair.Lent();
    pair.party.As(guest, [&] { std::move(lease).Forget(); });
    CHECK(lease.GetState() == Lease::State::kEnded);
    int frames = 0;
    pair.party.Until([&] { return ++frames > 60; }, "a moment passes");
    CHECK(pair.host.Actors.at(pair.guard).Copy); // still the guest's: nothing given back
    pair.party.Leave(guest);
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).Copy; }, "the host takes it back itself");
}

SCENARIO("A lease let go before the host's answer does not swallow a new ask", "[pair-claim][lease]")
{
    GuardPair pair;
    World& guest = pair.party.Guest();
    auto& claims = guest.ctx().at<ClaimService>();
    Lease second;
    pair.party.As(guest, [&] {
        const uint32_t cGuardId = *Utils::GetSessionIdByFormId(pair.copy);
        const auto cPlayer = Side(pair.guest).Own(FakeEngine::kPlayer);
        (void)claims.Borrow(Payloads::Claim::kKillMove, *cPlayer, 1, {{cGuardId, true}}); // let go at once, pending
        second = claims.Borrow(Payloads::Claim::kKillMove, *cPlayer, 2, {{cGuardId, true}});
    });
    CHECK(second.GetState() == Lease::State::kPending);
    pair.party.Until([&] { return second.GetState() != Lease::State::kPending; }, "the host answers it");
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).Copy; }, "the guard is back with the host");
}

SCENARIO("A guest's kill move victim stays the guest's until its ragdoll rests, then goes back a still corpse", "[combat][kill-move][pair-claim][kept-corpse]")
{
    // Skyrim (duo, kill-move-victim-kept-till-rest, 2026-12-08): the guest's victim died at its blow and went back 0.03 s
    // later with its 18 bodies still falling; the host's game then ran its own pair's kill over it (or lost the death),
    // and the guest's body, a copy again, was pulled onto the host's frames mid-fall. Now the guest keeps it until every
    // body sleeps (kill-moves.md, "The holder keeps the corpse"): its rest goes first, then the give-back.
    constexpr uint8_t cBodies = 3;
    GuardPair pair;
    uint32_t session = 0;
    pair.party.As(pair.party.Host(), [&] { session = *Utils::GetSessionIdByFormId(pair.guard); });
    for (uint8_t i = 0; i < cBodies; ++i)
    {
        FakeEngine::Body bone;
        bone.Flight.Body.Position = {30.f, 40.f, 40.f + 20.f * static_cast<float>(i)};
        bone.RagdollOf = pair.guard;
        pair.host.Bodies[{.Actor = pair.guard, .Index = i}] = bone;
        bone.RagdollOf = pair.copy;
        pair.guest.Bodies[{.Actor = session, .Index = i}] = bone;
    }
    pair.GuestSwings();
    pair.Lent();
    pair.party.Until([&] { return pair.host.Actors.at(pair.guard).InPair; }, "the host's game plays the pair");

    // The blow on the guest's game: it dies there and its ragdoll falls, thrown off sideways.
    pair.party.As(pair.party.Guest(), [&] {
        pair.guest.ClipKillActor(pair.copy);
        for (uint8_t i = 0; i < cBodies; ++i)
            pair.guest.Knock({.Actor = session, .Index = i}, {150.f, 0.f, 200.f}, {0.f, 1.f, 0.f});
    });
    pair.party.Frame();
    REQUIRE(pair.guest.IsActorDead(pair.copy));
    const auto cAwake = [&] {
        return std::ranges::any_of(pair.guest.Bodies, [&](const auto& acBody) { return acBody.second.RagdollOf == pair.copy && acBody.second.Awake; });
    };
    bool backMidFall = false;
    pair.party.Until([&] {
        pair.party.As(pair.party.Guest(), [&] { (void)pair.guest.ActorRagdollAtRest(pair.copy); }); // its physics steps
        backMidFall |= pair.guest.Actors.at(pair.copy).Copy && cAwake();
        return pair.guest.Actors.at(pair.copy).Copy;
    }, "the guard goes back to the host");
    CHECK_FALSE(backMidFall);
    CHECK_FALSE(cAwake());
    // The host's guard is dead, by the guest's player, before it is the host's again; its own pair's late kill counts for nothing.
    pair.party.Until([&] { return !pair.host.Actors.at(pair.guard).Copy; }, "the host takes the guard back");
    CHECK(pair.host.IsActorDead(pair.guard));
    CHECK(pair.host.Actors.at(pair.guard).KilledBy == PlayerCopy(pair.host));
    // Where the guest's body came to rest is where the host's lies.
    pair.party.Until([&] {
        for (uint8_t i = 0; i < cBodies; ++i)
            if (glm::distance(pair.host.Bodies.at({.Actor = pair.guard, .Index = i}).Flight.Body.Position,
                              pair.guest.Bodies.at({.Actor = session, .Index = i}).Flight.Body.Position) > FakeEngine::kRagdollNear)
                return false;
        return true;
    }, "the host's guard lies where the guest's came to rest");
}
