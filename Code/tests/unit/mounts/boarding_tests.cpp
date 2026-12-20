#include <catch2/catch.hpp>
#include <mounts/rules/Boarding.h>
#include <mounts/rules/Dismount.h>
#include <mounts/rules/Passenger.h>
#include <party/rules/Activities.h>

using namespace Coop;
namespace
{
constexpr ActorLife horse{SubjectId{1}, LifeId{2}}, rider{SubjectId{3}, LifeId{4}}, driver{SubjectId{5}, LifeId{6}};
constexpr PlayerId ana{1}, ben{2};
constexpr ActionId ride{7}, permission{11};
constexpr Boarding offer{permission, ride, horse, rider, ben, 8};
constexpr RidePress press{horse, rider, ride, 8};
constexpr ActorFacts mount{horse, ana, false, true};
constexpr ActorFacts player{rider, ben, true, true};
} // namespace

TEST_CASE("An empty period cannot become permission to board a later ride", "[mounts][holds]")
{
    Horse free{horse, ride};
    auto use = mount;
    auto guest = player;
    CHECK(std::get<Board>(DecideBoard(&free, use, guest, ben, press, nullptr)) == Board::Drive);
    CHECK(std::get<RideRefusal>(DecideBoard(nullptr, use, guest, ben, press, nullptr)) ==
          RideRefusal{press, RideReason::Unavailable});
    CHECK(std::get<RideRefusal>(DecideBoard(&free, use, guest, ana, press, nullptr)) ==
          RideRefusal{press, RideReason::Unavailable});
    guest.use = Claim{Role::Boarding, permission};
    CHECK(std::get<RideRefusal>(DecideBoard(&free, use, guest, ben, press, &offer)) ==
          RideRefusal{press, RideReason::Unavailable});
    auto fresh = press;
    ++fresh.number;
    CHECK(std::get<Board>(DecideBoard(&free, use, guest, ben, fresh, &offer)) == Board::ReplaceOfferAndDrive);
    guest.use = Claim{Role::Passenger, permission};
    CHECK(std::get<RideRefusal>(DecideBoard(&free, use, guest, ben, fresh, &offer)) ==
          RideRefusal{fresh, RideReason::Unavailable});
    guest.use.reset();
    free.state = Driven{{ana, driver, 1}};
    free.ride = ActionId{15};
    use.use = Claim{Role::Ridden, free.ride};
    CHECK(std::get<RideRefusal>(DecideBoard(&free, use, guest, ben, press, nullptr)) ==
          RideRefusal{press, RideReason::Changed});
    fresh.rideSeen = free.ride;
    CHECK(std::get<Board>(DecideBoard(&free, use, guest, ben, fresh, nullptr)) == Board::Join);
    guest.alive = false;
    CHECK(std::get<RideRefusal>(DecideBoard(&free, use, guest, ben, fresh, nullptr)) ==
          RideRefusal{fresh, RideReason::Unavailable});
    CHECK(std::get<RideRefusal>(DecideBoard(&free, use, guest, ben, press, nullptr)) ==
          RideRefusal{press, RideReason::Changed});
    CHECK_FALSE(CanStartTogether(player, player));
}

TEST_CASE("Seat permission and its result belong to one driver, rider and press", "[mounts][passengers]")
{
    Horse driven{horse, ride, Driven{{ana, driver, 1}}};
    SeatView seen;
    REQUIRE(CanUseOffer(offer, press, &driven, rider, seen));
    CHECK_FALSE(CanUseOffer(offer, std::nullopt, &driven, rider, seen));
    CHECK_FALSE(CanUseOffer(offer, press, nullptr, rider, seen));
    seen.link = Interaction{WorldId{5}, rider, horse, 99, 8, permission};
    CHECK_FALSE(CanUseOffer(offer, press, &driven, rider, seen));
    const SeatAttempt attempt{offer, OfferPhase::Installing};
    seen.tick = 25;
    seen.pending = true;
    CHECK_FALSE(ResolveSeat(attempt, seen).report);
    seen.pending = false;
    seen.nodes = MountNodes{{WorldId{5}, rider, 1, 2, 3, 4}, {WorldId{5}, horse, 4, 5, 6, 7}};
    seen.quickStarted = true;
    seen.sitState = 3;
    seen.controller = Saddle{*seen.link, *seen.nodes};
    const BoardingResult refused{horse, rider, permission, SeatOutcome::Refused, 25};
    CHECK(ResolveSeat(attempt, seen).report == refused);
    seen.graph = seen.controller;
    const BoardingResult result{horse, rider, permission, SeatOutcome::Seated, 25};
    const auto seated = ResolveSeat(attempt, seen);
    CHECK(seated.report == result);
    CHECK_FALSE(seated.clearAttempt);
    const auto awaitingHost = ResolveSeat({offer, OfferPhase::Reported}, seen);
    CHECK_FALSE(awaitingHost.report);
    CHECK_FALSE(awaitingHost.clearAttempt);
    ++seen.nodes->horse.model;
    CHECK(ResolveSeat(attempt, seen).report == refused);
    CHECK(ResolveSeat(attempt, seen).clearAttempt);

    auto guest = player;
    guest.use = Claim{Role::Boarding, permission};
    CHECK(ResolveBoarding(ana, offer, driven, guest, result) == Resolution::Ignore);
    CHECK(ResolveBoarding(ben, offer, driven, guest, result) == Resolution::Confirm);
    driven.ride = ActionId{30};
    CHECK(ResolveBoarding(ben, offer, driven, guest, result) == Resolution::Cancel);
    guest.use = Claim{Role::Boarding, ActionId{21}};
    CHECK(ResolveBoarding(ben, offer, driven, guest, result) == Resolution::Ignore);
}

TEST_CASE("Boarding uses current nodes behind the driver of this ride", "[mounts][passengers]")
{
    constexpr WorldId world{9};
    const Horse driven{horse, ride, Driven{{ana, driver, 1}}};
    const MountNodes nodes{{world, rider, 1, 2, 3, 4}, {world, horse, 4, 5, 6, 7}};
    SeatView seen;
    seen.nodes = nodes;
    CHECK_FALSE(BoardingNodes(world, rider, driven, seen));
    seen.slot = Interaction{world, rider, horse, 44, 1, ride};
    CHECK_FALSE(BoardingNodes(world, rider, driven, seen));
    seen.slot = Interaction{world, driver, horse, 44, 1, ride};
    CHECK(BoardingNodes(world, rider, driven, seen) == nodes);
    CHECK_FALSE(BoardingNodes(WorldId{10}, rider, driven, seen));
    CHECK_FALSE(BoardingNodes(world, driver, driven, seen));
    seen.pending = true;
    CHECK_FALSE(BoardingNodes(world, rider, driven, seen));
    seen.pending = false;
    seen.nodes.reset();
    CHECK_FALSE(BoardingNodes(world, rider, driven, seen));
}

TEST_CASE("Only the original seated driver can bring a solo interaction into the party", "[mounts][ride-recovery]")
{
    constexpr WorldId world{9};
    const MountNodes nodes{{world, rider, 1, 2, 3, 4}, {world, horse, 4, 5, 6, 7}};
    SeatView seen;
    seen.nodes = nodes;
    seen.mounted = true;
    seen.sitState = 3;
    seen.seatedPose = true;
    CHECK_FALSE(CanAdoptRide(world, rider, horse, seen));
    seen.slot = Interaction{world, driver, horse};
    CHECK_FALSE(CanAdoptRide(world, rider, horse, seen));
    seen.slot = Interaction{world, rider, horse, 44, press.number};
    CHECK_FALSE(CanAdoptRide(world, rider, horse, seen));
    seen.slot = Interaction{world, rider, horse};
    CHECK(CanAdoptRide(world, rider, horse, seen));
    CHECK_FALSE(CanAdoptRide(WorldId{5}, rider, horse, seen));
    seen.riderPairClip = true;
    CHECK_FALSE(CanAdoptRide(world, rider, horse, seen));
    seen.riderPairClip = false;
    seen.pending = true;
    CHECK_FALSE(CanAdoptRide(world, rider, horse, seen));
    seen.pending = false;

    const Interaction link{world, rider, horse, 44, press.number};
    const RideStart start{press, link, permission};
    const Seat seat{horse, rider, rider, permission, permission, 12, press.number};
    seen.slot = seen.link = link;
    CHECK_FALSE(CanAdoptRide(world, rider, horse, seen));
    CHECK(ResolveDriver(start, seen) == SeatOutcome::Refused);
    seen.soloSeat = true;
    CHECK(ResolveDriver(start, seen) == SeatOutcome::Seated);
    CHECK(DecidePassengerSeat(seat, seen, 12, nullptr) == SeatStep::Done);
    seen.slot.reset();
    CHECK(ResolveDriver(start, seen) == SeatOutcome::Refused);
    seen.slot = link;
    seen.soloSeat = false;
    auto rebuilt = nodes;
    ++rebuilt.horse.model;
    seen.nodes = rebuilt;
    CHECK(DecidePassengerSeat(seat, seen, 12, nullptr) == SeatStep::Seat);
}

TEST_CASE("Cancelling waits only for native work on this seat and never reports twice", "[mounts][passengers]")
{
    SeatAttempt attempt{offer};
    SeatView seen;
    seen.pending = true;
    seen.tick = 17;
    const BoardingResult refused{horse, rider, permission, SeatOutcome::Refused, 17};
    CHECK_FALSE(ResolveSeat(attempt, seen).report);
    attempt.cancelled = true;
    const auto before = ResolveSeat(attempt, seen);
    CHECK(before.report == refused);
    CHECK(before.clearAttempt);

    for (const auto phase : {OfferPhase::Installing, OfferPhase::Reported})
    {
        attempt.phase = phase;
        seen.pending = true;
        const auto pending = ResolveSeat(attempt, seen);
        CHECK_FALSE(pending.report);
        CHECK_FALSE(pending.clearAttempt);
        seen.pending = false;
        const auto done = ResolveSeat(attempt, seen);
        CHECK(done.clearAttempt);
        if (phase == OfferPhase::Installing)
            CHECK(done.report == refused);
        else
            CHECK_FALSE(done.report);
    }
}

TEST_CASE("Only the wait for a seat before native installation expires", "[mounts][passengers][ride-recovery]")
{
    SeatAttempt attempt{offer};
    CHECK_FALSE(OfferExpired(attempt, 5000));
    attempt.waitingSince = 5000;
    SECTION("A rebuilding seat gets three seconds")
    {
        CHECK_FALSE(OfferExpired(attempt, 7999));
        CHECK(OfferExpired(attempt, 8000));
    }
    SECTION("A clock reset cancels the old wait immediately")
    {
        CHECK(OfferExpired(attempt, 4999));
        CHECK(OfferExpired(attempt, 0));
    }
    SECTION("Neither a stall nor a clock reset interrupts native work")
    {
        attempt.phase = OfferPhase::Installing;
        CHECK_FALSE(OfferExpired(attempt, 9000));
        CHECK_FALSE(OfferExpired(attempt, 0));
        attempt.phase = OfferPhase::Reported;
        CHECK_FALSE(OfferExpired(attempt, 9000));
        CHECK_FALSE(OfferExpired(attempt, 0));
    }
}

TEST_CASE("A refused get-on cannot end another interaction even on the same horse", "[mounts][one-rider]")
{
    const Interaction original{WorldId{9}, rider, horse, 44, 8};
    SeatView seen;
    seen.link = original;
    seen.gettingOnOff = true;
    seen.riderPairClip = true;
    CHECK(DecideRefusedRide(press, original, seen, false) == RefusedStep::Wait);
    seen.gettingOnOff = false;
    CHECK(DecideRefusedRide(press, original, seen, false) == RefusedStep::EndPair);
    CHECK(DecideRefusedRide(press, original, seen, true) == RefusedStep::Wait);
    seen.riderPairClip = false;
    CHECK(DecideRefusedRide(press, original, seen, true) == RefusedStep::Stop);
    ++seen.link->serial;
    CHECK(DecideRefusedRide(press, original, seen, true) == RefusedStep::Done);
    ++seen.link->press;
    CHECK(DecideRefusedRide(press, {}, seen, false) == RefusedStep::Done);
}

TEST_CASE("Ride needs the current horse and the player actually in its slot", "[mounts][passengers]")
{
    Horse current{horse, ride};
    CHECK(CanBeginRide(&current, horse, rider, rider));
    CHECK_FALSE(CanBeginRide(&current, horse, rider, driver));
    CHECK_FALSE(CanBoardRide(&current, horse, driver, ben, rider));
    current.state = NpcRide{driver};
    CHECK_FALSE(CanBoardRide(&current, horse, driver, ben, rider));
    current.state = Driven{{ana, driver, 1}};
    CHECK_FALSE(CanBeginRide(&current, horse, rider, rider));
    CHECK(CanBoardRide(&current, horse, driver, ben, rider));
    CHECK_FALSE(CanBoardRide(&current, horse, rider, ben, rider));
    CHECK_FALSE(CanBoardRide(&current, horse, driver, ana, driver));
    CHECK_FALSE(CanBoardRide(&current, {horse.actor, LifeId{80}}, driver, ben, rider));
    std::get<Driven>(current.state).passengers.emplace(ben, Passenger{rider, permission, 20});
    CHECK_FALSE(CanBoardRide(&current, horse, driver, ben, rider));
}

TEST_CASE("A rider can end only their part of the same ride", "[mounts][passengers]")
{
    const Horse driven{horse, ride, Driven{{ana, driver, 1}, 20, {{ben, Passenger{rider, permission, 30}}}}};
    const RideEnd off{horse, rider, permission};
    const RideEnd stop{horse, driver, ride};
    CHECK(DecideRideEnd(ben, driven, off) == RideExit::RemovePassenger);
    CHECK(DecideRideEnd(ana, driven, off) == RideExit::Ignore);
    CHECK(DecideRideEnd(ben, driven, stop) == RideExit::Ignore);
    CHECK(DecideRideEnd(ana, driven, stop) == RideExit::EndRide);
    CHECK(DecideRideEnd(ben, driven, {horse, rider, ActionId{73}}) == RideExit::Ignore);
    CHECK(DecideRideEnd(ana, {horse, ride, Starting{{ana, driver, 1}}}, stop) == RideExit::EndRide);
}

TEST_CASE("A rebuild drops old bindings, an exit keeps the link, and another link is left untouched",
          "[mounts][passengers][lifetime]")
{
    const WorldId world{1};
    const MountNodes nodes{{world, rider, 1, 2, 3, 4}, {world, horse, 4, 5, 6, 7}};
    const Interaction link{world, rider, horse, 99, 8, permission};
    const RideLink record{link, permission, Saddle{link, nodes}};
    SeatView seen;
    seen.link = link;
    seen.nodes = nodes;
    const SeatAttempt boarding{offer, OfferPhase::Installing};
    const auto keep = DecideCleanup(record, seen, nullptr, {}, boarding);
    CHECK(keep.step == LinkStep::Keep);
    CHECK_FALSE(keep.releaseBindings);
    ++seen.nodes->horse.model;
    const auto changed = DecideCleanup(record, seen, nullptr, {}, boarding);
    CHECK(changed.step == LinkStep::Keep);
    CHECK(changed.releaseBindings);
    seen.sitState = 4;
    seen.riderPairClip = true;
    CHECK(DecideCleanup(record, seen, nullptr, {}, {}).step == LinkStep::WaitForExit);
    seen.sitState = 0;
    CHECK(DecideCleanup(record, seen, nullptr, {}, {}).step == LinkStep::Stop);
    ++seen.link->serial;
    CHECK(DecideCleanup(record, seen, nullptr, {}, {}).step == LinkStep::Forget);
}

TEST_CASE("A copy leaves the saddle during its exit but a local rider keeps the native transition",
          "[mounts][leave-saddle]")
{
    const Horse driven{horse, ride, Driven{{ana, driver, 1}, 20}};
    const Interaction link{WorldId{1}, driver, horse, 99, 0, ride};
    const RideLink record{link, ride};
    SeatView seen;
    seen.link = link;
    seen.slot = link;
    seen.sitState = 4;
    seen.riderPairClip = true;
    const auto local = DecideCleanup(record, seen, &driven, {}, {});
    CHECK(local.step == LinkStep::Keep);
    CHECK_FALSE(local.releaseBindings);
    const auto copy = DecideCleanup(record, seen, &driven, {}, {}, ExitProgress{100, 7});
    CHECK(copy.step == LinkStep::LeaveSaddle);
    CHECK(copy.releaseBindings);
    CHECK_FALSE(copy.endHorsePair);
    seen.link.reset();
    seen.slot.reset();
    CHECK(DecideCleanup(record, seen, &driven, {}, {}, ExitProgress{100, 7}).step == LinkStep::LeaveSaddle);
    seen.mounted = true; // A different native interaction is never our exit.
    CHECK(DecideCleanup(record, seen, &driven, {}, {}, ExitProgress{100, 7}).step == LinkStep::Forget);
}

TEST_CASE("A driver reports once and gives back a grant received after detach", "[mounts][req:features/mounts:R1]")
{
    RideStart start{press};
    SeatView seen;
    seen.gettingOnOff = true;
    start.phase = DetachDriver(start.phase);
    CHECK_FALSE(ResolveDriver(start, seen));
    start.grant = permission;
    CHECK(ResolveDriver(start, seen) == SeatOutcome::Refused);

    start.phase = DriverPhase::Starting;
    CHECK_FALSE(ResolveDriver(start, seen));
    seen.gettingOnOff = false;
    seen.sitState = 3;
    const WorldId world{9};
    start.link = seen.link = Interaction{world, rider, horse, 44, press.number};
    seen.nodes = MountNodes{{world, rider, 1, 2, 3, 4}, {world, horse, 4, 5, 6, 7}};
    seen.controller = seen.graph = Saddle{*seen.link, *seen.nodes};
    CHECK(ResolveDriver(start, seen) == SeatOutcome::Seated);
    ++seen.link->serial;
    CHECK(ResolveDriver(start, seen) == SeatOutcome::Refused);
    start.phase = DriverPhase::Reported;
    CHECK_FALSE(ResolveDriver(start, seen));
    CHECK(DetachDriver(start.phase) == DriverPhase::Refused);
    CHECK(DetachDriver(DriverPhase::EndingPair) == DriverPhase::EndingPair);
    CHECK(RefuseDriver(DriverPhase::EndingPair) == DriverPhase::EndingPair);
}

TEST_CASE("Only a changed native rider is a new horse report", "[mounts][req:features/mounts:R2]")
{
    Horse current{horse, ride};
    HorseReport seen{horse};
    CHECK(HorseChanged(nullptr, seen));
    CHECK_FALSE(HorseChanged(&current, seen));
    seen.npc = rider;
    CHECK(HorseChanged(&current, seen));
    current.state = NpcRide{rider};
    CHECK_FALSE(HorseChanged(&current, seen));
    seen.npc.reset();
    CHECK(HorseChanged(&current, seen));
    current.state = Driven{{ana, driver, 1}};
    CHECK_FALSE(HorseChanged(&current, seen));
}

TEST_CASE("A seated passenger loses the driver without starting another action on the horse",
          "[mounts][passengers][slide][req:features/mounts:R3]")
{
    const WorldId world{1};
    const Interaction link{world, rider, horse, 13, 8, permission};
    const RideLink passenger{link, permission};
    Horse free{horse, ActionId{12}};
    SeatView seen;
    seen.nodes = MountNodes{{world, rider, 20, 2, 3, 4}, {world, horse, 5, 6, 7, 8}};
    seen.link = link;
    seen.quickStarted = true;
    seen.sitState = 3;
    seen.seatedPose = true;
    const auto plan = [&] { return DecideCleanup(passenger, seen, &free, {}, {}); };
    SECTION("The passenger is ready")
    {
        const auto ready = plan();
        CHECK(ready.step == LinkStep::LeaveSaddle);
        CHECK(ready.releaseBindings);
        CHECK_FALSE(ready.endHorsePair);
    }
    SECTION("The horse has gone") { CHECK(DecideCleanup(passenger, seen, nullptr, {}, {}).step == LinkStep::Stop); }
    SECTION("The driver copy is still getting off with the horse's capsule disabled")
    {
        seen.horseCollides = false;
        seen.tick = 1200;
        const auto held = plan();
        REQUIRE(held.step == LinkStep::WaitForExit);
        CHECK_FALSE(held.releaseBindings);
        auto waiting = passenger;
        waiting.exit = held.exit;
        seen.tick += 77;
        CHECK(DecideCleanup(waiting, seen, &free, {}, {}).step == LinkStep::WaitForExit);
        seen.horseCollides = true;
        CHECK(DecideCleanup(waiting, seen, &free, {}, {}).step == LinkStep::LeaveSaddle);
        // A missing collision update alone cannot strand the passenger or start a new horse action.
        seen.horseCollides = false;
        seen.tick = 4200;
        const auto leave = DecideCleanup(waiting, seen, &free, {}, {});
        CHECK(leave.step == LinkStep::LeaveSaddle);
        waiting.exit = leave.exit; // A reader can delay the call until the next frame.
        ++seen.tick;
        CHECK(DecideCleanup(waiting, seen, &free, {}, {}).step == LinkStep::LeaveSaddle);
    }
    SECTION("The horse is still finishing the driver's exit")
    {
        seen.horseChanging = true;
        seen.tick = 1200;
        auto waiting = passenger;
        REQUIRE(plan().step == LinkStep::WaitForExit);
        waiting.exit = plan().exit;
        seen.tick += 200;
        CHECK(DecideCleanup(waiting, seen, &free, {}, {}).step == LinkStep::WaitForExit);
        seen.horseChanging = false;
        CHECK(DecideCleanup(waiting, seen, &free, {}, {}).step == LinkStep::LeaveSaddle);
        seen.horseChanging = true;
        seen.tick += 3000;
        CHECK(DecideCleanup(waiting, seen, &free, {}, {}).step == LinkStep::Stop);
    }
    SECTION("The driver is still riding")
    {
        free.state = Driven{{ana, driver, 4}, 5, {{ben, {rider, permission, 10}}}};
        CHECK(plan().step == LinkStep::Keep);
    }
    SECTION("The passenger's own dismount has begun")
    {
        seen.gettingOnOff = true;
        CHECK(plan().step == LinkStep::WaitForExit);
    }
    SECTION("A new driver does not turn the old passenger's release into a forced stop")
    {
        free.state = Starting{{ana, driver, 9}};
        CHECK(plan().step == LinkStep::LeaveSaddle);
    }
    SECTION("An interrupted seat still needs a forced stop")
    {
        SECTION("Boarding is incomplete") { seen.pending = true; }
        SECTION("No successful passenger activation") { seen.quickStarted = false; }
        SECTION("Pose is gone") { seen.seatedPose = false; }
        SECTION("No rider model") { seen.nodes.reset(); }
        SECTION("Rider already in a pair") { seen.riderPairClip = true; }
        SECTION("Horse has a new life") { free.body.life = LifeId{27}; }
        CHECK(plan().step == LinkStep::Stop);
    }
}

TEST_CASE("Only this game's passenger leaving its seat starts a landing",
          "[mounts][passengers][slide][req:features/mounts:R3]")
{
    const WorldId world{1};
    RideLink seat{{world, rider, horse, 13, 4, ride}, ride};
    CHECK(StartsLanding(seat, rider));
    CHECK_FALSE(StartsLanding(seat, driver));
    CHECK(DropsThroughHorse(seat, rider));
    CHECK(DropsThroughHorse(seat, driver));
    SECTION("Its own drive ends with the exit clip")
    {
        seat.link.action = {};
        CHECK_FALSE(DropsThroughHorse(seat, rider));
    }
    SECTION("Already landing") { seat.phase = LinkPhase::OnFoot; }
    SECTION("Stopped by force, which stands it up") { seat.phase = LinkPhase::Ending; }
    CHECK_FALSE(StartsLanding(seat, rider));
}

TEST_CASE("Only a supported passenger still in the old riding pose needs a reset",
          "[mounts][passengers][slide][req:features/mounts:R3]")
{
    const WorldId world{1};
    const PassengerLanding landing{{world, rider, 20, 2, 3, 4}, 500};
    SeatView seen;
    seen.grounded = true;
    seen.seatedPose = true;
    SECTION("Supported without a fall")
    {
        CHECK(DecideLanding(landing, seen, 499) == LandingStep::Done);
        CHECK(DecideLanding(landing, seen, 700) == LandingStep::Wait);
        CHECK(DecideLanding(landing, seen, 1500) == LandingStep::Stand);
        CHECK(DecideLanding(landing, seen, 3500) == LandingStep::Done);
    }
    SECTION("Still falling")
    {
        seen.grounded = false;
        CHECK(DecideLanding(landing, seen, 1500) == LandingStep::Wait);
        CHECK(DecideLanding(landing, seen, 3500) == LandingStep::Done);
    }
    SECTION("Sliding down from the seat with its controller supported")
    {
        // native-mounted-join 20261220-141431: 129 units in 2.7 s, on the horse and its driver all the way.
        auto slide = FollowLanding(landing, 130, 520);
        CHECK(slide.from == 130.f);
        CHECK(slide.stillSince == 500);
        seen.height = 85;
        slide = FollowLanding(slide, seen.height, 1500);
        CHECK(slide.stillSince == 1500);
        CHECK(DecideLanding(slide, seen, 1500) == LandingStep::Wait);
        seen.height = 30;
        slide = FollowLanding(slide, seen.height, 3600);
        CHECK(DecideLanding(slide, seen, 3600) == LandingStep::Stand);
        SECTION("It stopped on the way, on a ledge beside the horse")
        {
            seen.height = 85;
            slide = FollowLanding(FollowLanding(landing, 130, 520), 85, 1500);
            slide = FollowLanding(slide, 85.5f, 2400);
            CHECK(slide.stillSince == 1500);
            CHECK(DecideLanding(slide, seen, 2400) == LandingStep::Wait);
            CHECK(DecideLanding(slide, seen, 2500) == LandingStep::Stand);
            CHECK(DecideLanding(slide, seen, 3500) == LandingStep::Done);
        }
        SECTION("It never comes down")
        {
            seen.height = 100;
            slide = FollowLanding(FollowLanding(landing, 130, 520), 100, 15400);
            CHECK(DecideLanding(slide, seen, 15400) == LandingStep::Wait);
            CHECK(DecideLanding(slide, seen, 15500) == LandingStep::Done);
        }
    }
    SECTION("The old pose no longer needs a reset")
    {
        SECTION("The graph recovered") { seen.seatedPose = false; }
        SECTION("Ragdoll") { seen.lying = true; }
        SECTION("Another mount") { seen.mounted = true; }
        SECTION("Another pair") { seen.riderPairClip = true; }
        SECTION("New activation") { seen.pending = true; }
        SECTION("Furniture") { seen.sitState = 3; }
        CHECK(DecideLanding(landing, seen, 1500) == LandingStep::Done);
    }
}

TEST_CASE("Steering and handback never disturb a new slot owner", "[mounts][hand-back][req:features/mounts:E3]")
{
    const Seat seat{horse, driver, driver, ride, ride, 12, 4};
    const Interaction link{WorldId{1}, driver, horse, 13, 0, ride};
    SeatView seen;
    seen.link = link;
    const auto repair = DecideReins(seat, driver, seen);
    CHECK(repair.restore);
    CHECK(repair.steering == true);
    seen.slot = link;
    seen.steering = true;
    CHECK_FALSE(DecideReins(seat, driver, seen).steering.has_value());
    CHECK(DecideReins(seat, rider, seen).steering == false);

    const Horse free{horse, ActionId{12}};
    RideLink copy{link, ride};
    copy.driverCopy = true;
    CHECK(DecideCleanup(copy, seen, &free, {}, {}).endHorsePair);
    const Horse driven{horse, ride, Driven{{ana, driver, 4}}};
    CHECK_FALSE(CanEndHorsePair(copy, seen, &driven, {}, false));
    CHECK(CanEndHorsePair(copy, seen, &driven, {}, true));
    CHECK_FALSE(CanEndHorsePair(copy, seen, &free, RideStart{press}, true));
    const Horse replacement{horse, ActionId{32}, Driven{{ana, driver, 5}}};
    CHECK_FALSE(CanEndHorsePair(copy, seen, &replacement, {}, true));
    CHECK_FALSE(CanEndHorsePair(RideLink{link, ride}, seen, &driven, {}, true));
    seen.sitState = 4;
    seen.riderPairClip = true;
    copy.phase = LinkPhase::OnFoot;
    seen.link.reset();
    seen.slot.reset();
    auto plan = DecideCleanup(copy, seen, &free, {}, {}, ExitProgress{100, 7});
    REQUIRE(plan.step == LinkStep::WaitForExit);
    copy.exit = plan.exit;
    plan = DecideCleanup(copy, seen, &free, {}, {}, ExitProgress{3200, 8});
    REQUIRE(plan.step == LinkStep::WaitForExit);
    copy.exit = plan.exit;
    CHECK(DecideCleanup(copy, seen, &free, {}, {}, ExitProgress{4000, 8}).step == LinkStep::WaitForExit);
    const auto stalled = DecideCleanup(copy, seen, &free, {}, {}, ExitProgress{6300, 8});
    CHECK(stalled.step == LinkStep::Forget);
    CHECK(stalled.endHorsePair);
    CHECK(DecideCleanup(copy, seen, &free, {}, {}).step == LinkStep::WaitForExit);
    seen.sitState = 0;
    copy.phase = LinkPhase::Linked;
    seen.link = link;
    seen.slot = link;
    seen.slot->serial++;
    CHECK_FALSE(CanEndHorsePair(copy, seen, &driven, {}, true));
    CHECK_FALSE(DecideReins(seat, rider, seen).steering.has_value());
    CHECK_FALSE(DecideCleanup(copy, seen, &free, {}, {}).endHorsePair);
    seen.link.reset();
    CHECK_FALSE(DecideCleanup(copy, seen, &free, {}, {}).endHorsePair);
    seen.slot.reset();
    seen.pending = true;
    CHECK_FALSE(DecideCleanup(copy, seen, &free, {}, {}).endHorsePair);
    seen.pending = false;
    seen.mounted = true;
    CHECK_FALSE(DecideCleanup(copy, seen, &free, {}, {}).endHorsePair);
    seen.mounted = false;
    CHECK(DecideCleanup(copy, seen, &free, {}, {}).endHorsePair);
    CHECK_FALSE(DecideCleanup(copy, seen, &replacement, {}, {}).endHorsePair);
    CHECK_FALSE(DecideCleanup(copy, seen, &free, RideStart{press}, {}).endHorsePair);
}
