#include <catch2/catch.hpp>
#include <crime/CrimeCallTypes.h>
#include <crime/rules/Alarms.h>
#include <crime/rules/Punishment.h>
#include <crime/rules/Witness.h>

using namespace Coop;

namespace
{
constexpr PlayerId host{1}, guest{2};
constexpr ActorLife thief{SubjectId{0x20}, LifeId{1}}, guard{SubjectId{0x30}, LifeId{2}};
} // namespace

TEST_CASE("A guest's warning never falls through to the host's own bag", "[crime][seizure]")
{
    CHECK(SuspectOfWarning(Suspect::Here) == WarningTarget::Original);
    CHECK(SuspectOfWarning(Suspect::OtherPlayer) == WarningTarget::Thief);
    CHECK(SuspectOfWarning(Suspect::Missing) == WarningTarget::Departed);

    SeizureFacts facts{.session = true, .host = true, .playing = true, .recipient = WarningTarget::Departed};
    auto plan = PlanSeizure(facts);
    CHECK_FALSE((plan.native || plan.report));
    facts.recipient = WarningTarget::Thief;
    facts.thief = thief;
    facts.owner = facts.destination = true;
    plan = PlanSeizure(facts);
    CHECK((!plan.native && plan.report));
    facts.owner = false;
    CHECK_FALSE(PlanSeizure(facts).report);
}

TEST_CASE("A sentence empties the host's bag natively and tells the guests", "[crime][seizure]")
{
    SeizureFacts facts{.session = true, .host = true, .playing = true, .sentencing = true, .destination = true};
    auto plan = PlanSeizure(facts);
    CHECK((plan.native && plan.report));
    facts.sentencing = false;
    plan = PlanSeizure(facts);
    CHECK((plan.native && !plan.report));
    facts.sentencing = true;
    facts.host = false;
    plan = PlanSeizure(facts);
    CHECK_FALSE((plan.native || plan.report));
    facts.session = false;
    CHECK(PlanSeizure(facts).native);
}

TEST_CASE("Only the host serves the party's sentence", "[crime][sentence]")
{
    CHECK(RunsPunishment(true, true, 5));
    CHECK_FALSE(RunsPunishment(false, true, 5));
    CHECK_FALSE(RunsPunishment(true, false, 5));
    CHECK_FALSE(RunsPunishment(true, true, 0));
    CHECK(PlanSentence(false, false, false, 40).native);
    CHECK_FALSE(PlanSentence(false, false, false, 40).share);
    CHECK(PlanSentence(true, true, true, 40).share);
    CHECK_FALSE(PlanSentence(true, true, true, 0).share);
    CHECK_FALSE(PlanSentence(true, false, true, 40).native);
    CHECK(JailBegan(5, 5, 3));
    CHECK_FALSE(JailBegan(5, 5, 0));
    CHECK_FALSE(JailBegan(5, 6, 3));
}

TEST_CASE("A paid fine calms the guards of that hold who were fighting a player", "[crime][sentence]")
{
    const std::vector<GuardFacts> guards{{guard, false, true, true},
                                         {{SubjectId{0x31}, LifeId{1}}, false, false, true},
                                         {{SubjectId{0x32}, LifeId{1}}, false, true, false},
                                         {thief, true, true, true}};
    CHECK(PaidFighters(guards) == std::vector{guard});
    CHECK(SettleFighter(Suspect::Here) == SettleStep::Reset);
    CHECK(SettleFighter(Suspect::OtherPlayer) == SettleStep::StopAndReset);
    CHECK(SettleFighter(Suspect::Npc) == SettleStep::Leave);
}

TEST_CASE("Returned evidence stops when the stack is gone", "[crime][seizure]")
{
    CHECK(CountReturned(5, 2).left == 3);
    CHECK(CountReturned(5, 5).left == 0);
    const auto gone = CountReturned(5, 0);
    CHECK(gone.failed);
    CHECK(gone.left == 0);
}

TEST_CASE("Only the host raises a theft alarm and a container menu waits for its result", "[crime][alarm]")
{
    TheftCall call{.host = true, .playing = true, .thief = Suspect::Here};
    CHECK(DecideTheft(call) == Accusation::Party);
    call.menuTotal = true;
    CHECK(DecideTheft(call) == Accusation::Ignore);
    call.replaying = true;
    CHECK(DecideTheft(call) == Accusation::Party);
    call.host = false;
    CHECK(DecideTheft(call) == Accusation::Ignore);
    call.thief = Suspect::Npc;
    CHECK(DecideTheft(call) == Accusation::Native);
    call.thief = Suspect::OtherPlayer;
    CHECK(DecideTheft(call) == Accusation::Ignore);
    CHECK(DecideCaughtPicking(false, true, Suspect::Npc) == Accusation::Report);
    CHECK(DecideCaughtPicking(true, true, Suspect::OtherPlayer) == Accusation::Ignore);
}

TEST_CASE("Only the host raises a sighting against a party member", "[crime][alarm]")
{
    CHECK(DecideSighting(true, true, Suspect::Here) == Accusation::Party);
    CHECK(DecideSighting(true, true, Suspect::OtherPlayer) == Accusation::Party);
    CHECK(DecideSighting(true, true, Suspect::Npc) == Accusation::Native);
    CHECK(DecideSighting(false, true, Suspect::Here) == Accusation::Ignore);
    CHECK(DecideSighting(true, false, Suspect::OtherPlayer) == Accusation::Ignore);
}

TEST_CASE("A broken pick is reported until the host answers for that opening", "[crime][alarm]")
{
    CHECK(CountsOpening(false, true));
    CHECK_FALSE(CountsOpening(true, true));
    CHECK_FALSE(CountsOpening(false, false));
    LockAttempt pick{.playing = true, .opening = 3, .lock = 0x1234};
    CHECK(DecideLock(pick) == LockStep::Report);
    CHECK(AcceptsCaught(3, 3));
    pick.caught = 3;
    CHECK(DecideLock(pick) == LockStep::Caught);
    pick.opening = 4;
    CHECK_FALSE(AcceptsCaught(4, 3));
    CHECK(DecideLock(pick) == LockStep::Report);
    pick.lock = 0xff000001;
    CHECK(DecideLock(pick) == LockStep::Ignore);
    pick.host = true;
    CHECK(DecideLock(pick) == LockStep::Party);
}

TEST_CASE("A finding judges one crime record and one witness", "[crime][witness]")
{
    const WitnessFinding finding{77, 0x30, {WitnessDecision::Seen}};
    CHECK(MatchFinding(&finding, 77, 0x30).decision == WitnessDecision::Seen);
    CHECK(MatchFinding(&finding, 77, 0x31).decision == WitnessDecision::Drop);
    CHECK(MatchFinding(&finding, 78, 0x30).decision == WitnessDecision::Native);
    CHECK(MatchFinding(nullptr, 77, 0x30).decision == WitnessDecision::Native);
}

TEST_CASE("An unread witness waits while the doer is present and not yet sensed", "[crime][witness]")
{
    const auto unread = JudgeWitness(true, true, -1000, thief);
    CHECK(StepWitness(unread, true, true, false) == WitnessStep::Wait);
    CHECK(StepWitness(unread, true, true, true) == WitnessStep::Drop);
    CHECK(StepWitness(unread, true, false, false) == WitnessStep::Drop);
    CHECK(StepWitness({WitnessDecision::Seen}, true, false, false) == WitnessStep::Seen);
    CHECK(StepWitness({WitnessDecision::Seen}, false, false, false) == WitnessStep::Wait);
    CHECK(StepWitness({}, false, false, false) == WitnessStep::Native);
}

TEST_CASE("A player is never the witness of the party's crime", "[crime][witness]")
{
    DetectionQuery query{.replaying = true, .playerTarget = true, .witnessIsPlayer = true};
    CHECK(WitnessDetection(query) == -1000);
    query.recorded = true;
    CHECK(WitnessDetection(query) == 1);
    query = {.replaying = true, .playerTarget = true};
    CHECK_FALSE(WitnessDetection(query));
    query = {.playerTarget = true, .recorded = true};
    CHECK_FALSE(WitnessDetection(query));
    CHECK_FALSE(MayHoldGrudge({.host = true, .playing = true, .guestTarget = true, .playerWitness = true}));
    CHECK(MayHoldGrudge({.host = true, .playing = true, .guestTarget = true}));
}

TEST_CASE("A guest's copy trespasses with the party and is warned once", "[crime][witness]")
{
    CHECK(MarkTrespass(true, true, false) == TrespassMark::Warn);
    CHECK(MarkTrespass(true, true, true) == TrespassMark::Keep);
    CHECK(MarkTrespass(true, false, true) == TrespassMark::Clear);
    CHECK(MarkTrespass(false, true, false) == TrespassMark::Clear);
    const auto attack = PlanUpkeep(false, true, false, true, false);
    CHECK((attack.copyAttack && attack.reset && !attack.detect));
    CHECK(ScheduleDetection(false, 500, 499).next == 500);
    CHECK(ScheduleDetection(true, 500, 499).run);
}

TEST_CASE("A departing guest takes back only a pickup the host has not granted", "[crime][alarm]")
{
    CHECK(WithdrawsAlarm(guest, guest));
    CHECK_FALSE(WithdrawsAlarm(host, guest));
    CHECK_FALSE(WithdrawsAlarm({}, guest));
}
