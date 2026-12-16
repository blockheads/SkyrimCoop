#include <catch2/catch.hpp>
#include <kill_moves/rules/Death.h>
#include <kill_moves/rules/Selection.h>

using namespace Coop;

namespace
{
constexpr WorldId world{8};
constexpr PlayerId starter{1}, other{2};
constexpr ActorLife lead{SubjectId{1}, LifeId{2}}, victim{SubjectId{3}, LifeId{4}};
constexpr PairActors actors{{world, lead, 12, 5, 2, 1}, {world, victim, 15, 1, 1, 3}};
constexpr NativeInstance started{InstanceId{9}, actors, 53, 42};
const Attack attack{lead, victim, 7, {6, 53, 42, 10, "pa_KillStart", "Victim"}};

PairRun Run(PairPhase aPhase, PairPlayback aPlayback = PairPlayback::Waiting)
{
    PairRun run;
    run.pair = {ActionId{16}, starter, attack, aPhase, {}};
    run.playback = aPlayback;
    return run;
}
} // namespace

TEST_CASE("A selection passes to Skyrim when closed and is refused while the player cannot act", "[kill-move][pick]")
{
    PairView view{world, lead, true};
    const SelectedSwing pick{attack, actors, true};
    CHECK(JudgePick(&view, pick, PairSource::Selection, true) == PairPickStep::Request);
    CHECK(JudgePick(&view, pick, PairSource::Granted, true) == PairPickStep::Native);
    CHECK(JudgePick(nullptr, pick, PairSource::Selection, true) == PairPickStep::Native);
    view.accepting = false;
    CHECK(JudgePick(&view, pick, PairSource::Selection, true) == PairPickStep::Native);
    CHECK(JudgePick(&view, pick, PairSource::Selection, false) == PairPickStep::Refuse);
    view.accepting = true;
    view.claims.push_back({ActionId{4}, lead, victim});
    CHECK(JudgePick(&view, pick, PairSource::Selection, true) == PairPickStep::Refuse);
}

TEST_CASE("The host counts each attacker's swing once", "[kill-move][pick]")
{
    const ActorFacts attacker{lead, starter, true, true};
    CHECK(CountsSwing(starter, attack, attacker, 6));
    CHECK_FALSE(CountsSwing(starter, attack, attacker, 7));
    CHECK_FALSE(CountsSwing(other, attack, attacker, 6));
    CHECK_FALSE(CountsSwing(starter, attack, {victim, starter, true, true}, 6));
}

TEST_CASE("A wind-up is admitted once and closes at its hit", "[kill-move][swing]")
{
    SwingMark mark{7, actors.victim};
    CHECK(AdmitsSwing(mark, attack, true));
    CHECK_FALSE(AdmitsSwing(mark, attack, false));
    CHECK_FALSE(SwingStillOpen(mark, 7));
    mark.admitted = true;
    CHECK_FALSE(AdmitsSwing(mark, attack, true));
    CHECK(SwingStillOpen(mark, 7));
    CHECK_FALSE(SwingStillOpen(mark, 8));
    mark.hit = true;
    CHECK_FALSE(SwingStillOpen(mark, 7));

    auto window = OpenSwing(attack, true, 100);
    CHECK_FALSE(window.closed);
    CHECK_FALSE(ReplacesSwing(&window, attack));
    CHECK(ReplacesSwing(nullptr, attack));
    CHECK(ClosesSwing(window, {lead, 7}));
    CHECK_FALSE(ClosesSwing(window, {lead, 8}));
    window = FollowSwing(window, SwingState{1}, 200);
    CHECK((window.started && !window.closed));
    CHECK(FollowSwing(window, SwingState{0}, 300).closed);
    CHECK(OpenSwing(attack, false, 100).closed);
}

TEST_CASE("Only the starter's live pair may kill and its graphs stay claimed until restored", "[kill-move][claim]")
{
    auto run = Run(PairPhase::Playing, PairPlayback::Playing);
    run.instance = started;
    auto claim = ClaimPair(run, starter, nullptr);
    CHECK((claim.mayKill && claim.ownsGraphs));
    CHECK_FALSE(ClaimPair(run, other, nullptr).mayKill);
    run.releasing = true;
    CHECK_FALSE(ClaimPair(run, starter, nullptr).mayKill);
    run = Run(PairPhase::Retired, PairPlayback::Finishing);
    CHECK(PublishesClaim(run));
    run.playback = PairPlayback::Restored;
    CHECK_FALSE(PublishesClaim(run));

    run = Run(PairPhase::Starting, PairPlayback::Performing);
    const auto action = PrepareAction(run.pair, actors, false, InstanceId{9});
    claim = ClaimPair(run, starter, &action);
    CHECK(claim.ownsGraphs);
    CHECK(claim.instance == started);
}

TEST_CASE("The starter plays the grant, others wait for its layout", "[kill-move][start]")
{
    CHECK(TriesStart(Run(PairPhase::Starting), starter, true));
    CHECK_FALSE(TriesStart(Run(PairPhase::Starting), other, true));
    CHECK(TriesStart(Run(PairPhase::Playing), other, true));
    CHECK_FALSE(TriesStart(Run(PairPhase::Starting), starter, false));
    auto run = Run(PairPhase::Starting);
    run.awaitingNotice = true;
    CHECK_FALSE(TriesStart(run, starter, true));
    CHECK_FALSE(TriesStart(Run(PairPhase::Starting, PairPlayback::Restored), starter, true));
}

TEST_CASE("A finished pair is reported and released once by its starter", "[kill-move][finish]")
{
    auto run = Run(PairPhase::Playing, PairPlayback::Playing);
    CHECK(DecideFinish(run, starter) == FinishStep::Report);
    CHECK(DecideFinish(run, other) == FinishStep::Finish);
    run.pair.phase = PairPhase::Retired;
    CHECK(DecideFinish(run, starter) == FinishStep::Finish);
    run.playback = PairPlayback::Finishing;
    CHECK(DecideFinish(run, starter) == FinishStep::Ignore);

    run = Run(PairPhase::Finishing, PairPlayback::Restored);
    CHECK(CanRelease(run, starter, false));
    CHECK_FALSE(CanRelease(run, starter, true));
    CHECK_FALSE(CanRelease(run, other, false));
    run.releasing = true;
    CHECK_FALSE(CanRelease(run, starter, false));
}

TEST_CASE("The victim gets its earlier clip permission back after the pair", "[kill-move][finish]")
{
    auto run = Run(PairPhase::Playing, PairPlayback::Restored);
    run.before.victim.emplace();
    run.before.victim->clipDeath = true;
    CHECK_FALSE(RestoredClipDeath(run, starter));
    run.releasing = true;
    CHECK(RestoredClipDeath(run, starter) == std::optional{true});
    CHECK_FALSE(RestoredClipDeath(run, other));
}

TEST_CASE("An early confirmation settles when the pair ends without a blow", "[kill-move][death]")
{
    const auto run = Run(PairPhase::Playing);
    ActorFacts fallen{victim, other, false, true, Claim{Role::Victim, ActionId{16}}};
    CHECK(ConfirmsDeath(other, run.pair, fallen));
    CHECK_FALSE(ConfirmsDeath(starter, run.pair, fallen));
    CHECK(OwesDeath(true, fallen));
    CHECK_FALSE(OwesDeath(false, fallen));
    fallen.use->role = Role::Attacker;
    CHECK_FALSE(ConfirmsDeath(other, run.pair, fallen));
    fallen.alive = false;
    CHECK_FALSE(OwesDeath(true, fallen));
    CHECK(DeathAfterLeaving(run.pair, true, lead) == victim);
    CHECK_FALSE(DeathAfterLeaving(run.pair, true, victim));
    CHECK_FALSE(DeathAfterLeaving(run.pair, false, lead));
}

TEST_CASE("A delivery that did not kill, or left no place, is no blow", "[kill-move][death]")
{
    const auto run = Run(PairPhase::Playing);
    const QueuedKill job{TaskId{45}, run.pair.id, started, lead, victim, Origin::ClipKill};
    KillDelivery done{world, job.task, victim, true, false, {SubjectId{87}}, 155};
    CHECK(ResolveBlow(run.pair, started, job, done));
    done.aliveAfter = true;
    CHECK_FALSE(ResolveBlow(run.pair, started, job, done));
    done.aliveAfter = false;
    done.aliveBefore = false;
    CHECK_FALSE(ResolveBlow(run.pair, started, job, done));
    done.aliveBefore = true;
    done.place = {};
    CHECK_FALSE(ResolveBlow(run.pair, started, job, done));
}

TEST_CASE("Only the pair's own clip kill is tracked past a protected victim", "[kill-move][death]")
{
    KillQuery kill{.origin = Origin::ClipKill,
                   .clipDeath = true,
                   .together = true,
                   .guarded = true,
                   .victim = actors.victim,
                   .killer = actors.attacker,
                   .victimPair = started,
                   .killerPair = started};
    CHECK(DecideQueuedKill(kill) == KillQueueStep::Track);
    kill.ended = true;
    CHECK(DecideQueuedKill(kill) == KillQueueStep::Refuse);
    kill.finishing = true;
    CHECK(DecideQueuedKill(kill) == KillQueueStep::Track);
    kill.origin.reset();
    CHECK(DecideQueuedKill(kill) == KillQueueStep::Refuse);
    kill.guarded = false;
    CHECK(DecideQueuedKill(kill) == KillQueueStep::Native);
    kill.origin = Origin::EndKill;
    kill.killer = actors.victim;
    CHECK(DecideQueuedKill(kill) == KillQueueStep::Native);
}

TEST_CASE("A death hold is released by who placed it", "[kill-move][death]")
{
    CHECK(DecideHoldRelease({.copy = true, .active = true, .count = 3}) == HoldRelease::End);
    CHECK(DecideHoldRelease({.prepared = true, .killMove = true, .count = 1}) == HoldRelease::Drop);
    CHECK(DecideHoldRelease({.prepared = true, .heldBefore = true, .killMove = true, .count = 1}) == HoldRelease::None);
    CHECK(DecideHoldRelease({.prepared = true, .killMove = true, .count = 2}) == HoldRelease::None);
    CHECK(DecideHoldRelease({.copy = true, .active = true}) == HoldRelease::None);
}

TEST_CASE("Restoring undoes only what the pair changed", "[kill-move][restore]")
{
    RestoreFacts facts{.prepared = true, .scene = true, .inClip = true, .killMove = true, .killerAssigned = true};
    CHECK_FALSE(facts.Inspect(RestoreStep::Camera));
    CHECK_FALSE(facts.Inspect(RestoreStep::Position));
    CHECK(facts.Inspect(RestoreStep::KillMove));
    CHECK(Undoes(RestoreStep::Clip, facts));
    CHECK(Undoes(RestoreStep::KillMove, facts));
    CHECK(Undoes(RestoreStep::Killer, facts));
    CHECK_FALSE(Undoes(RestoreStep::Random, facts));
    CHECK_FALSE(Undoes(RestoreStep::Position, facts));
    facts.killedBefore = facts.dead = true;
    CHECK_FALSE(facts.Inspect(RestoreStep::KillMove));
    CHECK_FALSE(Undoes(RestoreStep::KillMove, facts));
    CHECK_FALSE(Undoes(RestoreStep::Killer, facts));

    facts = {.prepared = true,
             .scene = true,
             .player = true,
             .firstPersonBefore = true,
             .camera = {.sameTarget = true, .thirdPerson = true},
             .failed = true,
             .sameCell = true};
    CHECK(Undoes(RestoreStep::Camera, facts));
    CHECK(Undoes(RestoreStep::Position, facts));
    facts.camera.sameTarget = false;
    facts.sameCell = false;
    CHECK_FALSE(Undoes(RestoreStep::Camera, facts));
    CHECK_FALSE(Undoes(RestoreStep::Position, facts));
    CHECK(LeavesFirstPerson({.sameTarget = true, .firstPerson = true}));
    CHECK_FALSE(LeavesFirstPerson({.sameTarget = false, .firstPerson = true}));
}

TEST_CASE("The host takes a role without a native reader but checks a loaded NPC", "[kill-move][role]")
{
    const ActorFacts npc{victim, other, false, true};
    CHECK(MayTakeRole(false, false, world, npc, {}));
    CHECK_FALSE(MayTakeRole(true, true, world, npc, {}));
    CHECK(MayTakeRole(true, true, world, npc, PairEligibility{.key = actors.victim, .processMe = true}));
    CHECK(MayTakeRole(true, true, world, {lead, starter, true, true}, {}));
    CHECK_FALSE(MayTakeRole(true, false, world, {lead, starter, true, true}, {}));
    CHECK_FALSE(CanEnterPair({.knockedDown = true}));
    CHECK(CanEnterPair({}));
}
