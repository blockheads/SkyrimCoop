#include <utility>
#include <catch2/catch.hpp>
#include <copy/Holds/ActionHolds.h>
#include <Messages/CharacterMessages.h>
#include <animation/ReplayState.h>

TEST_CASE("A replayed pair on this game's player goes by the host's answer to its hold", "[copies][replay-state][kill-move]")
{
    using namespace ReplayState;
    // A kill move waits for the host's answer; refused, it is never played.
    CHECK(SettlePairedReplay(false, HoldAnswer::kUnknown) == PairOutcome::kWait);
    CHECK(SettlePairedReplay(true, HoldAnswer::kUnknown) == PairOutcome::kWait);
    CHECK(SettlePairedReplay(false, HoldAnswer::kRefused) == PairOutcome::kSkip);
    CHECK(SettlePairedReplay(true, HoldAnswer::kRefused) == PairOutcome::kSkip);
    // Held: played on a free player; one in its own kill move lost the hold, and yields.
    CHECK(SettlePairedReplay(false, HoldAnswer::kHeld) == PairOutcome::kPlay);
    CHECK(SettlePairedReplay(true, HoldAnswer::kHeld) == PairOutcome::kYield);
    // No kill move (a pair's other half coming back, a mount's pair): played unless the player is in a pair.
    CHECK(SettlePairedReplay(false, HoldAnswer::kNotNeeded) == PairOutcome::kPlay);
    CHECK(SettlePairedReplay(true, HoldAnswer::kNotNeeded) == PairOutcome::kSkip);
}

TEST_CASE("A replayed pair is made here with a partner of this game's own, a player or an NPC alike", "[copies][replay-state][kill-move]")
{
    using namespace ReplayState;
    CHECK(PairsHere(false, false));
    CHECK_FALSE(PairsHere(false, true)); // a mount: its owner played its half
    CHECK_FALSE(PairsHere(true, false)); // a copy: each on its own stream
    CHECK(PairOnStream(true));
    CHECK_FALSE(PairOnStream(false));
}

TEST_CASE("A blocked mark refuses an owner's pair, never a replayed one", "[copies][replay-state][kill-move]")
{
    CHECK(ReplayState::PairMarkClear(true, false));
    CHECK_FALSE(ReplayState::PairMarkClear(false, false));
    CHECK(ReplayState::PairMarkClear(false, true));
}

TEST_CASE("A copy in a pair takes no plain action of its owner", "[copies][replay-state][kill-move]")
{
    CHECK(ReplayState::HeldByPair(true, false));
    CHECK_FALSE(ReplayState::HeldByPair(true, true));
    CHECK_FALSE(ReplayState::HeldByPair(false, false));
}

TEST_CASE("A yielded clip's blow is dropped until its player attacks anew", "[copies][replay-state][kill-move]")
{
    CHECK(ReplayState::CancelledBlow(true));
    CHECK_FALSE(ReplayState::CancelledBlow(false));
    CHECK(ReplayState::StartsAttack("attackStart"));
    CHECK(ReplayState::StartsAttack("attackPowerStartLeft"));
    CHECK(ReplayState::StartsAttack("pa_KillMoveI"));
    CHECK_FALSE(ReplayState::StartsAttack("KillMoveI")); // the victim's half
    CHECK_FALSE(ReplayState::StartsAttack("moveStop"));
}

TEST_CASE("pairedStop is sent again only while the cancelled clip plays", "[copies][replay-state][kill-move]")
{
    CHECK(ReplayState::ResendPairStop(1, false, true));
    CHECK_FALSE(ReplayState::ResendPairStop(0, false, true));
    CHECK_FALSE(ReplayState::ResendPairStop(1, true, true)); // a new kill move
    CHECK_FALSE(ReplayState::ResendPairStop(1, false, false));
}

TEST_CASE("Contact kills a kill move's victim only when both halves are this game's", "[copies][replay-state][kill-move]")
{
    CHECK(ReplayState::ContactKills(false));
    CHECK_FALSE(ReplayState::ContactKills(true));
}

TEST_CASE("A copy holds its pose until its owner's death, or its time", "[copies][replay-state][kill-move]")
{
    CHECK(ReplayState::PoseHeld(100, 200, false));
    CHECK_FALSE(ReplayState::PoseHeld(200, 200, false));
    CHECK_FALSE(ReplayState::PoseHeld(100, 200, true));
    CHECK_FALSE(ReplayState::PoseHeld(100, 0, false));
}

TEST_CASE("A copy getting off its mount is on its own body until its sit state leaves wants-to-stand", "[replay][graph-stream]")
{
    // Nothing else marks it: a copy's exit sets no GETTING_ON_OFF_MOUNT (Actor::Dismount 37906 never runs for it).
    CHECK(ReplayState::CopyOwnBody(false, false, false, ReplayState::kSitWantsToStand));
    CHECK_FALSE(ReplayState::CopyOwnBody(false, false, false, 0));
    CHECK_FALSE(ReplayState::CopyOwnBody(false, false, false, 3)); // sitting: riding, on its stream
    CHECK(ReplayState::CopyOwnBody(false, false, true, 2)); // getting on: the engine's flag
    CHECK(ReplayState::CopyOwnBody(true, false, false, 0));
    CHECK(ReplayState::CopyOwnBody(false, true, false, 0));
}

TEST_CASE("An action carries its owner's graph state only for copies that take actions", "[replay-state]")
{
    CHECK(ReplayState::CarriesGraphState(false, false, false));
    CHECK_FALSE(ReplayState::CarriesGraphState(true, false, false)); // a pair's half
    CHECK_FALSE(ReplayState::CarriesGraphState(false, true, false)); // its copies replay its stream
    CHECK(ReplayState::CarriesGraphState(false, true, true));        // on its own body: its copies play its actions
    CHECK_FALSE(ReplayState::CarriesGraphState(true, true, true));
}

TEST_CASE("A copy stays on its stream through its owner's pair when its partner here is a copy too", "[replay-state][pair-stream]")
{
    CHECK(ReplayState::PairOnStream(true)); // a kill move's or a mount's alike
    CHECK_FALSE(ReplayState::PairOnStream(false)); // this game's own actor, or not here: the instance or the action plays it
}

TEST_CASE("A pa_Kill action puts both actors in a kill move, as the engine's own test of its name", "[replay-state][pair-stream]")
{
    CHECK(ReplayState::EntersKillMove("pa_KillMove1HMWolfA"));
    CHECK(ReplayState::EntersKillMove("PA_KILLMOVEI")); // strnicmp
    CHECK_FALSE(ReplayState::EntersKillMove("pa_1HMShieldBash"));
    CHECK_FALSE(ReplayState::EntersKillMove("KillMove1HMWolfA")); // the victim's half
    CHECK_FALSE(ReplayState::EntersKillMove("pa_K"));
}

TEST_CASE("ReplayState: a copy getting onto a mount collides with nothing until seated", "[replay][passengers]")
{
    CHECK(ReplayState::GettingOnMount(true, ReplayState::kSitGettingOn));
    CHECK_FALSE(ReplayState::GettingOnMount(false, ReplayState::kSitGettingOn)); // a chair's sit
    CHECK(ReplayState::GettingOnMount(true, 0)); // linked, stepping onto its mark against the horse
    CHECK_FALSE(ReplayState::GettingOnMount(true, ReplayState::kSitSeated));
    CHECK_FALSE(ReplayState::GettingOnMount(true, ReplayState::kSitWantsToStand));
    CHECK_FALSE(ReplayState::GettingOnMount(false, 0));
}

TEST_CASE("ReplayState: a copy seated on a mount takes the engine's position writes", "[replay][passengers]")
{
    CHECK(ReplayState::CopyTakesEnginePlace(true, false, 0));                         // stepped: its controller's place
    CHECK(ReplayState::CopyTakesEnginePlace(false, true, ReplayState::kSitSeated));   // its seat's sync controller
    CHECK_FALSE(ReplayState::CopyTakesEnginePlace(false, false, 0));                  // placed by the sync alone
    CHECK_FALSE(ReplayState::CopyTakesEnginePlace(false, true, ReplayState::kSitGettingOn)); // its clip, not its seat
    CHECK_FALSE(ReplayState::CopyTakesEnginePlace(false, false, ReplayState::kSitSeated));  // a chair: no mount
}

TEST_CASE("A copy's bodies take its owner's layer only while they are not its own ragdoll's", "[replay-state][copy-ragdoll]")
{
    CHECK(ReplayState::TakesOwnerBodies(false, 0, false, false));
    CHECK_FALSE(ReplayState::TakesOwnerBodies(true, 0, false, false));
    CHECK_FALSE(ReplayState::TakesOwnerBodies(false, 6, false, false)); // getting up, not lying (37491): limbs simulated
    CHECK_FALSE(ReplayState::TakesOwnerBodies(false, 0, true, false));  // a kill move's victim: its graph's ragdoll
    CHECK_FALSE(ReplayState::TakesOwnerBodies(false, 0, false, true));  // dead, or out of it at its blow, held for its owner's death
}

TEST_CASE("A copy takes its half of a pair this game plays, and no other action of its own", "[copies][replay-state][kill-move]")
{
    using namespace ReplayState;
    CHECK_FALSE(CopyTakesAction(false, false, false));
    CHECK(CopyTakesAction(true, false, false));
    CHECK(CopyTakesAction(false, true, false));
    CHECK(CopyTakesAction(false, false, true)); // a taken NPC's half, both copies here
}

TEST_CASE("A copy's replay behind its owner still finds the answer to an earlier hold", "[copies][replay-state][kill-move]")
{
    using ReplayState::HoldAnswer;
    ActionHolds holds;
    // Two kill moves answered before the copy here played the first: one refused, one granted as hold 4.
    holds.Set(7, {100, 0, false});
    holds.Set(7, {200, 4, true});
    CHECK(holds.Of(7, 100) == HoldAnswer::kRefused);
    CHECK(holds.Of(7, 200) == HoldAnswer::kHeld);
    CHECK(holds.Of(7, 300) == HoldAnswer::kUnknown);
    holds.End(4); // its last member back
    CHECK(holds.Of(7, 200) == HoldAnswer::kRefused);
}

TEST_CASE("ActionHolds entries leave once the copy's replay passes them, or when the actor leaves", "[copies][replay-state][holds]")
{
    using ReplayState::HoldAnswer;
    ActionHolds holds;
    holds.Set(7, {100, 1, true});
    holds.Set(7, {200, 2, true});
    holds.Set(8, {150, 3, false});
    holds.Passed(7, 100);
    CHECK(holds.Of(7, 100) == HoldAnswer::kUnknown);
    CHECK(holds.Of(7, 200) == HoldAnswer::kHeld);
    CHECK(holds.Of(8, 150) == HoldAnswer::kRefused);
    holds.Passed(7, 250);
    CHECK(holds.Of(7, 200) == HoldAnswer::kUnknown);
    holds.Forget(8);
    CHECK(holds.Of(8, 150) == HoldAnswer::kUnknown);
}

TEST_CASE("A copy's half of a kill move is left to its attacker's pair on this game", "[copies][replay-state][kill-move]")
{
    CHECK(ReplayState::HalfLeftToPair("pa_KillMoveI", true));
    CHECK_FALSE(ReplayState::HalfLeftToPair("pa_KillMoveI", false)); // no attacker here: its half is all there is
    CHECK_FALSE(ReplayState::HalfLeftToPair("KillMoveI", true));     // the attacker's own action
    CHECK_FALSE(ReplayState::HalfLeftToPair("HorseEnter", true));    // a mount's pair: not a kill move
    CHECK_FALSE(ReplayState::HalfLeftToPair("", true));
}

TEST_CASE("A copy in a kill move before its pair takes its owner's plain actions unplayed", "[copies][replay-state][kill-move]")
{
    CHECK(ReplayState::HeldBeforePair(true, false, false));
    CHECK_FALSE(ReplayState::HeldBeforePair(true, true, false));   // in its pair: as before (HeldByPair, once staged)
    CHECK_FALSE(ReplayState::HeldBeforePair(true, false, true));   // a pair's own action
    CHECK_FALSE(ReplayState::HeldBeforePair(false, false, false)); // no kill move: played
}

TEST_CASE("A copy's counted kill runs only in a kill move this game holds the hold of", "[animation][kill-move]")
{
    // Skyrim: KillImpl 37896 under a deferred kill only counts (38617: MiddleHigh +0x2F8 from 1 up).
    CHECK(ReplayState::ClipKills(true, 2));
    CHECK_FALSE(ReplayState::ClipKills(true, 1));  // held, nothing counted: the clip's kill has not come
    CHECK_FALSE(ReplayState::ClipKills(true, 0));
    CHECK_FALSE(ReplayState::ClipKills(false, 2)); // no hold: it dies with its owner
}
