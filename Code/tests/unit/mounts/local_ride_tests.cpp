#include <catch2/catch.hpp>
#include <mounts/RideCallTypes.h>
#include <mounts/rules/Dismount.h>
#include <mounts/rules/LocalRide.h>
using namespace Coop;

namespace
{
constexpr ActorLife kHorse{SubjectId{1}, LifeId{2}}, kRider{SubjectId{3}, LifeId{4}}, kDriver{SubjectId{5}, LifeId{6}};
constexpr PlayerId kAna{1}, kBen{2};
constexpr WorldId kWorld{5};
constexpr ActionId kRide{7}, kBoarding{11};
constexpr RidePress kPress{kHorse, kRider, kRide, 8};
constexpr Boarding kOffer{kBoarding, kRide, kHorse, kRider, kBen, 8};
const Interaction kDriving{kWorld, kRider, kHorse, 99, 8};
const Interaction kRiding{kWorld, kRider, kHorse, 99, 8, kBoarding};
const MountNodes kNodes{{kWorld, kRider, 1, 2, 3, 4}, {kWorld, kHorse, 4, 5, 6, 7}};
} // namespace

TEST_CASE("One press at a time reaches a horse and a seat reservation holds the next",
          "[mounts][req:features/mounts:R1]")
{
    const Horse empty{kHorse, kRide}, ridden{kHorse, kRide, Driven{{kAna, kDriver, 1}}};
    RideDesk desk;
    const auto ride = [&] { return CanPressRide(desk, &empty, kHorse, kRider, kRider); };
    const auto seat = [&] { return CanPressSeat(desk, &ridden, kHorse, kDriver, kBen, kRider); };
    CHECK(ride());
    CHECK(seat());
    CHECK_FALSE(CanPressRide(desk, nullptr, kHorse, kRider, kRider));
    CHECK_FALSE(CanPressRide(desk, &ridden, kHorse, kRider, kRider));
    desk.offer = OfferPhase::Waiting;
    CHECK(CanReserveSeat(desk));
    desk.waiting = true;
    CHECK(ride()); // A free horse can replace the wait for a seat.
    CHECK_FALSE(seat());
    desk.waiting = false;
    desk.occupied = kDriving;
    CHECK_FALSE(ride());
    CHECK_FALSE(seat());
    CHECK(CanReserveSeat(desk));
    const auto blocked = [&](RideDesk aDesk) {
        desk = aDesk;
        CHECK_FALSE(ride());
        CHECK_FALSE(seat());
        CHECK_FALSE(CanReserveSeat(desk));
    };
    blocked({.call = kPress});
    blocked({.offer = OfferPhase::Installing});
    blocked({.accepting = false});
    blocked({.starting = true});
    blocked({.reserved = true});
}

TEST_CASE("A start withdraws the pending seat and an earlier life never asks for a horse", "[mounts][one-rider]")
{
    const SeatAttempt attempt{kOffer};
    const auto current = DecideStart({kPress}, &attempt, kRider);
    CHECK(current.withdrawOffer);
    CHECK(current.request);
    CHECK(current.phase == DriverPhase::Starting);
    const auto old = DecideStart({kPress}, nullptr, {kRider.actor, LifeId{9}});
    CHECK_FALSE(old.withdrawOffer);
    CHECK_FALSE(old.request);
    CHECK(old.phase == DriverPhase::Refused);
    CHECK_FALSE(CanSendPress(kPress, kDriver));
}

TEST_CASE("A solo ride is reported before it is adopted", "[mounts][ride-recovery]")
{
    SeatView seen;
    seen.nodes = kNodes;
    seen.mounted = seen.seatedPose = true;
    seen.sitState = 3;
    seen.slot = Interaction{kWorld, kRider, kHorse};
    const HorseReport report{kHorse};
    const Horse empty{kHorse, kRide};
    CHECK(DecideAdoption(kWorld, kRider, report, nullptr, seen) == AdoptStep::Report);
    CHECK(DecideAdoption(kWorld, kRider, report, &empty, seen) == AdoptStep::Adopt);
    seen.gettingOnOff = true;
    CHECK(DecideAdoption(kWorld, kRider, report, &empty, seen) == AdoptStep::Ignore);
}

TEST_CASE("A refused driver keeps the horse only until Skyrim lets go", "[mounts][hand-back]")
{
    RideStart start{kPress};
    start.phase = DriverPhase::Refused;
    CHECK(AttachedHorse(&start, nullptr, nullptr, kRider) == kHorse);
    start.phase = DriverPhase::Detached;
    CHECK_FALSE(AttachedHorse(&start, nullptr, nullptr, kRider));

    const Horse driven{kHorse, kRide, Driven{{kBen, kRider, 8}}};
    RideLink link{kDriving};
    CHECK(AttachedHorse(nullptr, &link, &driven, kRider) == kHorse);
    CHECK_FALSE(AttachedHorse(nullptr, &link, nullptr, kRider));
    CHECK_FALSE(AttachedHorse(nullptr, &link, &driven, kDriver));
    link.phase = LinkPhase::Ending;
    CHECK_FALSE(AttachedHorse(nullptr, &link, &driven, kRider));

    RideLink seat{kRiding, kBoarding, Saddle{kRiding, kNodes}};
    CHECK(RidesAlong(&seat, kRider));
    CHECK_FALSE(RidesAlong(&seat, kDriver));
    CHECK_FALSE(AttachedHorse(nullptr, &seat, &driven, kRider));
    seat.installed.reset();
    CHECK_FALSE(RidesAlong(&seat, kRider));
    CHECK_FALSE(RidesAlong(nullptr, kRider));
}

TEST_CASE("One detach refuses an unsent result or ends the ride, never both", "[mounts][one-rider]")
{
    const Horse driven{kHorse, kRide, Driven{{kBen, kRider, 8}}};
    RideLink row{kDriving, kRide};
    const RideStart start{kPress, kDriving, kRide};
    const BoardingResult result{kHorse, kRider, kRide, SeatOutcome::Seated};
    DetachFacts facts{.world = kWorld, .local = kRider, .row = &row, .start = &start, .result = &result};
    auto plan = DecideDetach(kDriving, facts);
    CHECK(plan.detachDriver);
    CHECK(plan.endLink);
    CHECK(plan.refuseResult);
    CHECK_FALSE(plan.end);

    facts.result = nullptr;
    plan = DecideDetach(kDriving, facts);
    CHECK_FALSE(plan.refuseResult);
    CHECK(plan.end == kRide);

    facts.row = nullptr;
    facts.horse = &driven;
    plan = DecideDetach(kDriving, facts);
    CHECK_FALSE(plan.endLink);
    CHECK(plan.end == kRide);
    facts.horse = nullptr;
    CHECK_FALSE(DecideDetach(kDriving, facts).end);

    const SeatAttempt attempt{kOffer, OfferPhase::Installing};
    facts = {.world = kWorld, .local = kRider, .attempt = &attempt};
    CHECK(DecideDetach(kRiding, facts).cancelOffer);
    CHECK_FALSE(DecideDetach(kDriving, facts).cancelOffer);

    row.phase = LinkPhase::Ending;
    facts = {.world = kWorld, .local = kRider, .row = &row, .start = &start};
    CHECK_FALSE(DecideDetach(kDriving, facts).detachDriver);
    facts = {.world = WorldId{6}, .local = kRider, .start = &start};
    CHECK_FALSE(DecideDetach(kDriving, facts).detachDriver);
}

TEST_CASE("A cancelled seat is never reported as taken", "[mounts][passengers]")
{
    const BoardingResult seated{kHorse, kRider, kBoarding, SeatOutcome::Seated};
    SeatAttempt attempt{kOffer};
    CHECK(FinalOutcome(seated, nullptr) == SeatOutcome::Seated);
    CHECK(FinalOutcome(seated, &attempt) == SeatOutcome::Seated);
    attempt.cancelled = true;
    CHECK(FinalOutcome(seated, &attempt) == SeatOutcome::Refused);
    attempt.offer.id = ActionId{12};
    CHECK(FinalOutcome(seated, &attempt) == SeatOutcome::Seated);
}

TEST_CASE("The host's horse row answers the press and the seat that asked for it", "[mounts][passengers]")
{
    CHECK(DecideOffer(kOffer, kBen, kPress, false) == RideOfferStep::Wait);
    CHECK(DecideOffer(kOffer, kAna, kPress, false) == RideOfferStep::Ignore);
    CHECK(DecideOffer(kOffer, kBen, {}, false) == RideOfferStep::Decline);
    CHECK(DecideOffer(kOffer, kBen, kPress, true) == RideOfferStep::Decline);
    auto other = kPress;
    ++other.number;
    CHECK(DecideOffer(kOffer, kBen, other, false) == RideOfferStep::Decline);

    constexpr ActionId granted{15};
    RideStart start{kPress};
    Horse row{kHorse, granted, Starting{{kBen, kRider, 8}}};
    const auto grant = [&] { return DecideGrant(start, row, kBen, kRider); };
    CHECK(grant() == GrantStep::Grant);
    row.state = Driven{{kBen, kRider, 8}};
    CHECK(grant() == GrantStep::Refuse);
    start.grant = granted;
    CHECK(grant() == GrantStep::Accept);
    row.state = Free{};
    CHECK(grant() == GrantStep::Refuse);
    start.grant = {};
    row.ride = kRide;
    CHECK(grant() == GrantStep::Keep);
    row.body = kDriver;
    CHECK(grant() == GrantStep::Keep);

    const SeatAttempt attempt{kOffer};
    Driven ride{{kAna, kDriver, 1}};
    row = {kHorse, kRide, ride};
    const auto seat = [&] { return DecideSeatGrant(attempt, row, kBen); };
    CHECK(seat() == GrantStep::Keep);
    ride.passengers.emplace(kBen, Passenger{kRider, kBoarding});
    row.state = ride;
    CHECK(seat() == GrantStep::Accept);
    ride.passengers.clear();
    row.state = ride;
    row.ride = granted;
    CHECK(seat() == GrantStep::Refuse);
    row.state = Free{};
    CHECK(seat() == GrantStep::Refuse);

    CHECK(LosesBody(kPress, kHorse));
    CHECK(LosesBody(kPress, kRider));
    CHECK_FALSE(LosesBody(kPress, kDriver));
}

TEST_CASE("Only the link being refused or boarded gives up the reins", "[mounts][hand-back]")
{
    SeatView seen;
    seen.link = kRiding;
    CHECK_FALSE(DropsReins(seen, kBoarding));
    seen.steering = true;
    CHECK(DropsReins(seen, kBoarding));
    CHECK_FALSE(DropsReins(seen, kRide));
    CHECK(DropsReins(seen, kRiding));
    CHECK_FALSE(DropsReins(seen, kDriving));
    seen.link.reset();
    CHECK_FALSE(DropsReins(seen, std::optional<Interaction>{}));
}

TEST_CASE("A rider who got off is not put back and Skyrim alone links the local player", "[mounts]")
{
    const Seat seat{.horse = kHorse, .rider = kRider, .driver = kDriver, .ride = kRide, .action = kBoarding};
    RideLink link{kRiding, kBoarding};
    CHECK(CanPresentSeat(seat, nullptr, nullptr));
    CHECK(CanPresentSeat(seat, nullptr, &link));
    link.phase = LinkPhase::OnFoot;
    CHECK_FALSE(CanPresentSeat(seat, nullptr, &link));
    link.action = kRide;
    CHECK(CanPresentSeat(seat, nullptr, &link));
    const RideStart start{kPress};
    CHECK_FALSE(CanPresentSeat(seat, &start, nullptr));

    SeatView seen;
    CHECK_FALSE(CanLinkSeat(seat, kRider, seen));
    CHECK(CanLinkSeat(seat, kDriver, seen));
    seen.link = kRiding;
    CHECK(CanLinkSeat(seat, kRider, seen));
}

TEST_CASE("Bindings left by a detached link are released once each", "[mounts][ride-recovery]")
{
    const Saddle old{kRiding, kNodes};
    auto other = old;
    other.nodes.rider.graph = 50;
    SeatView seen;
    CHECK(OrphanedBindings(seen, kBoarding).empty());
    seen.controller = seen.graph = old;
    CHECK(OrphanedBindings(seen, kBoarding) == std::vector{old});
    seen.graph = other;
    CHECK(OrphanedBindings(seen, kBoarding) == std::vector{old, other});
    CHECK(OrphanedBindings(seen, kRide).empty());
    seen.link = kRiding;
    CHECK(OrphanedBindings(seen, kBoarding).empty());

    RideLink record{kRiding, kBoarding, old};
    CHECK(DecideBinding(record, seen) == BindingStep::Keep);
    record.lastAttempt = old;
    CHECK(DecideBinding(record, seen) == BindingStep::Release);
    record.installed.reset();
    CHECK(DecideBinding(record, seen) == BindingStep::Keep);
    seen.graph = seen.controller;
    seen.nodes = kNodes;
    CHECK(DecideBinding(record, seen) == BindingStep::Settle);
    seen.pending = true;
    CHECK(DecideBinding(record, seen) == BindingStep::Keep);
}

TEST_CASE("A copy lands once when its link ends and the local passenger lands itself", "[mounts][passengers]")
{
    RideLink record{kRiding, kBoarding};
    using Phase = LinkPhase;
    CHECK_FALSE(DecideCleanupEnd(false, record, Phase::Linked, true, kDriver).landCopy);
    auto end = DecideCleanupEnd(true, record, Phase::Linked, true, kDriver);
    CHECK(end.forget);
    CHECK(end.landCopy);
    CHECK_FALSE(DecideCleanupEnd(true, record, Phase::Linked, true, kRider).landCopy);
    record.phase = Phase::OnFoot;
    end = DecideCleanupEnd(false, record, Phase::Linked, true, kDriver);
    CHECK_FALSE(end.forget);
    CHECK(end.landCopy);
    CHECK_FALSE(DecideCleanupEnd(true, record, Phase::OnFoot, true, kDriver).landCopy);
    record.phase = Phase::Ending;
    CHECK_FALSE(DecideCleanupEnd(false, record, Phase::Linked, true, kDriver).forget);
    CHECK(DecideCleanupEnd(false, record, Phase::Linked, false, kDriver).forget);

    SeatView seen;
    CHECK_FALSE(NeedsPassengerLanding(record, seen, kRider));
    seen.nodes = kNodes;
    CHECK(NeedsPassengerLanding(record, seen, kRider));
    CHECK_FALSE(NeedsPassengerLanding(record, seen, kDriver));
}

TEST_CASE("A departing body ends the one thing it holds", "[mounts][passengers][req:features/mounts:R2]")
{
    std::map<PlayerId, Boarding> offers;
    std::map<SubjectId, Horse> horses;
    auto& horse = horses[kHorse.actor];
    horse = {kHorse, kRide, Driven{{kAna, kDriver, 1}, 0, {{kBen, {kRider, kBoarding}}}}};
    const auto seat = DecideRideLoss(kRider, offers, horses);
    CHECK(seat.step == BodyLoss::LeaveSeat);
    CHECK(seat.player == kBen);
    CHECK(seat.boarding == kBoarding);
    CHECK(DecideRideLoss(kDriver, offers, horses).step == BodyLoss::EndRide);
    CHECK(DecideRideLoss(kHorse, offers, horses).step == BodyLoss::RemoveHorse);
    CHECK(DecideRideLoss({SubjectId{77}, LifeId{1}}, offers, horses).step == BodyLoss::None);
    horse.state = Starting{{kAna, kDriver, 1}};
    CHECK(DecideRideLoss(kDriver, offers, horses).step == BodyLoss::EndRide);
    horse.state = NpcRide{kDriver};
    CHECK(DecideRideLoss(kDriver, offers, horses).step == BodyLoss::EndRide);
    offers.emplace(kBen, kOffer);
    const auto offer = DecideRideLoss(kRider, offers, horses);
    CHECK(offer.step == BodyLoss::CancelOffer);
    CHECK(offer.player == kBen);

    RideEnd end{kHorse, kRider, kRide, ActorSample{kHorse, {}, 42}};
    CHECK(LastHorseSample(end));
    end.last->body = kRider;
    CHECK_FALSE(LastHorseSample(end));
    end.last.reset();
    CHECK_FALSE(LastHorseSample(end));
}

TEST_CASE("Mount callbacks watch only this player's approach and the installation in progress", "[mounts]")
{
    CHECK(CanOfferSeat(false, false));
    CHECK_FALSE(CanOfferSeat(true, false));
    CHECK_FALSE(CanOfferSeat(false, true));
    CHECK(AsksForRide({}, kHorse, kRider, kRider));
    CHECK_FALSE(AsksForRide({}, kHorse, kDriver, kRider));
    CHECK_FALSE(AsksForRide({}, kHorse, kRider, {kRider.actor, LifeId{5}}));
    CHECK_FALSE(AsksForRide(kPress, kHorse, kRider, kRider));
    CHECK(AsksForRide(kPress, kDriver, kRider, kRider));
    CHECK(WatchesLink(true, kDriver, kRider));
    CHECK(WatchesLink(false, kRider, kRider));
    CHECK_FALSE(WatchesLink(false, kDriver, kRider));

    LinkSeen seen{.link = {kWorld, kRider, kHorse, 99}, .player = kRider};
    CHECK_FALSE(ClaimLink(seen));
    seen.approach = kPress;
    auto claim = ClaimLink(seen);
    REQUIRE(claim);
    CHECK(claim->link.press == kPress.number);
    CHECK(claim->endsApproach);
    seen.installing = Interaction{kWorld, kRider, kHorse, 0, 4, kBoarding};
    claim = ClaimLink(seen);
    REQUIRE(claim);
    CHECK(claim->link.action == kBoarding);
    CHECK(claim->link.serial == 99);
    CHECK_FALSE(claim->endsApproach);
    seen.soloPress = 12;
    CHECK_FALSE(ClaimLink(seen));
    seen.approach.reset();
    seen.installing.reset();
    claim = ClaimLink(seen);
    REQUIRE(claim);
    CHECK(claim->solo);
    CHECK(claim->link.press == 12);
    seen.player = kDriver;
    CHECK_FALSE(ClaimLink(seen));
}

TEST_CASE("The horse census skips carcasses, known rides and unreadable riders", "[mounts][ride-recovery]")
{
    CHECK(DecideHorseSighting({}, kRider) == HorseSighting::Report);
    CHECK(DecideHorseSighting({.dead = true}, kRider) == HorseSighting::Skip);
    CHECK(DecideHorseSighting({.occupied = true}, kRider) == HorseSighting::Skip);
    CHECK(DecideHorseSighting({.occupied = true, .tracked = true, .rider = kRider}, kRider) == HorseSighting::Skip);
    CHECK(DecideHorseSighting({.occupied = true, .rider = kRider}, kRider) == HorseSighting::Solo);
    CHECK(DecideHorseSighting({.occupied = true, .rider = kDriver}, kRider) == HorseSighting::Report);
}

TEST_CASE("Leaving a saddle waits out the native transition and passengers go before the driver",
          "[mounts][passengers]")
{
    CHECK(DecideSaddleExit({.local = true, .quickStarted = true, .sitState = 3}) == SaddleExit::EndRide);
    CHECK(DecideSaddleExit({.local = true, .sitState = 3}) == SaddleExit::None);
    CHECK(DecideSaddleExit({.local = true, .quickStarted = true, .gettingOnOff = true, .sitState = 3}) ==
          SaddleExit::None);
    CHECK(DecideSaddleExit({.local = true, .quickStarted = true, .sitState = 4}) == SaddleExit::None);
    CHECK(DecideSaddleExit({.gettingOnOff = true, .sitState = 4}) == SaddleExit::FinishDismount);
    CHECK(DecideSaddleExit({.sitState = 3}) == SaddleExit::None);

    const std::vector<SeatedRider> riders{{kDriving, false}, {kRiding, true}};
    CHECK(DismountOrder(riders) == std::vector{kRiding, kDriving});
}
