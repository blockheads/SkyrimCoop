#include <catch2/catch.hpp>
#include <travel/rules/Moves.h>
using namespace Coop;

namespace
{
constexpr PlayerId kLocal{1}, kOther{2};
const Destination kRoom{0, {SubjectId{14}, 1}};
} // namespace

TEST_CASE("A queued script move waits until nothing else owns the native slot", "[travel][req:features/travel:R1]")
{
    const Landing move;
    Landing next;
    CHECK(DecideQueued({}, nullptr) == QueuedStep::Wait);
    CHECK(DecideQueued({}, &next) == QueuedStep::Move);
    CHECK(DecideQueued({.move = &move}, &next) == QueuedStep::Wait);
    CHECK(DecideQueued({.departing = true}, &next) == QueuedStep::Wait);
    CHECK(DecideQueued({.held = 3}, &next) == QueuedStep::Wait);
    CHECK(DecideQueued({.completed = true}, &next) == QueuedStep::Wait);
    next.story = true;
    CHECK(DecideQueued({}, &next) == QueuedStep::Story);

    CHECK_FALSE(CanFollow({}));
    CHECK(CanFollow({.move = &move}));
    CHECK_FALSE(CanFollow({.move = &move, .held = 3}));
    CHECK_FALSE(CanFollow({.move = &move, .completed = true}));
    CHECK(CanGather(true, 0, false));
    CHECK_FALSE(CanGather(false, 0, false));
    CHECK_FALSE(CanGather(true, 3, false));
    CHECK_FALSE(CanGather(true, 0, true));
}

TEST_CASE("A vision's return waits behind it while a competing door replaces both", "[travel][req:features/travel:R1]")
{
    const Journey back{ActionId{9}, kOther, 2, TravelOrder::Story, kRoom};
    Landing vision{.journey = {ActionId{8}, kOther, 1, TravelOrder::Settle, kRoom}, .story = true};
    CHECK(DecideLeg(back, OrderStep::Follow, &vision, false) == LegStep::Queue);
    CHECK(DecideLeg(back, OrderStep::Follow, nullptr, true) == LegStep::Queue);
    CHECK(DecideLeg(back, OrderStep::Follow, nullptr, false) == LegStep::Continue);
    CHECK(DecideLeg(back, OrderStep::Lead, &vision, true) == LegStep::Continue);
    vision.journey.order = TravelOrder::Story;
    CHECK(DecideLeg(back, OrderStep::Follow, &vision, false) == LegStep::Continue);
    auto door = back;
    door.order = TravelOrder::Start;
    CHECK(DecideLeg(door, OrderStep::Follow, &vision, true) == LegStep::Supersede);
}

TEST_CASE("A deed is queued once even when a later map trip is still being decided", "[travel]")
{
    const Journey deed{ActionId{5}, kLocal, 0, TravelOrder::Deed, kRoom};
    CHECK(DecideOrder(deed, kLocal, {}, nullptr, ActionId{4}) == OrderStep::Deed);
    CHECK(DecideOrder(deed, kLocal, {}, nullptr, deed.trip) == OrderStep::Ignore);
    CHECK(DecideOrder(deed, kOther, {}, nullptr) == OrderStep::Ignore);
}

TEST_CASE("An answer releases only the native move this player is holding", "[travel][req:features/travel:R1]")
{
    const Journey trip{ActionId{5}, kLocal, 3, TravelOrder::Start, kRoom};
    CHECK(AnswersHeldMove(trip, kLocal, 3));
    CHECK_FALSE(AnswersHeldMove(trip, kLocal, 4));
    CHECK_FALSE(AnswersHeldMove(trip, kOther, 3));
    CHECK_FALSE(AnswersHeldMove({ActionId{5}, kLocal}, kLocal, 0));
}

TEST_CASE("The leader's horse travels natively and a follower brings its own", "[travel][mounts]")
{
    Journey trip{ActionId{5}, kLocal, 3, TravelOrder::Settle, {7, {{}, -1.f, 4096.f}}, true};
    const auto leading = DescribeDeparture(trip, true);
    CHECK(leading.leading);
    CHECK(leading.alreadyThere);
    CHECK(leading.fast);
    CHECK_FALSE(leading.bringHorse);
    CHECK_FALSE(leading.personal);
    CHECK(leading.grid == TravelCell{-1, 1});
    const auto following = DescribeDeparture(trip, false);
    CHECK(following.bringHorse);
    CHECK_FALSE(leading.CarryMount(false, true, true));
    CHECK(following.CarryMount(false, true, true));
    CHECK_FALSE(following.CarryMount(true, true, true));
    CHECK_FALSE(following.CarryMount(false, false, true));
    CHECK_FALSE(following.CarryMount(false, true, false));
    CHECK_FALSE(following.alreadyThere);
    trip.order = TravelOrder::Recall;
    CHECK(DescribeDeparture(trip, false).personal);
}

TEST_CASE("An unsupported destination cancels a map marker but finishes a script's move", "[travel]")
{
    const QueuedMove marker{.marker = 8}, script{kRoom}, door{kRoom, 0, true};
    CHECK(DecideLocalDeparture(marker, false, {}).step == DepartStep::RefuseMap);
    CHECK(DecideLocalDeparture(script, false, Destination{}).step == DepartStep::RunScript);
    const auto event = [](const QueuedMove& aMove, bool aStory) {
        const auto departure = DecideLocalDeparture(aMove, aStory, kRoom);
        CHECK(departure.step == DepartStep::Ask);
        return departure.event;
    };
    CHECK(event(marker, false) == TravelEvent::Fast);
    CHECK(event(door, false) == TravelEvent::Door);
    CHECK(event(script, false) == TravelEvent::Depart);
    CHECK(event(door, true) == TravelEvent::Story);
}

TEST_CASE("A completion belongs to one follower move, a forced move, a personal one or a trip", "[travel]")
{
    const Landing move{.journey = {.trip = ActionId{5}}, .issued = 3};
    TravelPass pass{.step = TravelGateStep::Run, .number = 3, .trip = ActionId{5}, .following = true};
    CHECK(DecideCompletion(pass, &move) == CompletionStep::Follower);
    CHECK(DecideCompletion(pass, nullptr) == CompletionStep::Ignore);
    pass.number = 4;
    CHECK(DecideCompletion(pass, &move) == CompletionStep::Ignore);
    pass.number = 3;
    pass.trip = ActionId{6};
    CHECK(DecideCompletion(pass, &move) == CompletionStep::Ignore);
    pass.following = false;
    CHECK(DecideCompletion(pass, nullptr) == CompletionStep::Arrived);
    pass.trip = {};
    CHECK(DecideCompletion(pass, nullptr) == CompletionStep::Here);
    pass.forced = true;
    CHECK(DecideCompletion(pass, nullptr) == CompletionStep::Forced);
}

TEST_CASE("A failed move retries soon, then slowly, and only a script's missing place gives up", "[travel]")
{
    Landing move{.journey = {.trip = ActionId{5}, .order = TravelOrder::Start}, .attempts = 1};
    const MoveAttempt queued{QueuedMove{kRoom}}, busy, missing{.unavailable = true};
    CHECK(DecideAttempt(move, queued, 1000).step == AttemptStep::Follow);
    CHECK(DecideAttempt(move, queued, 1000).retry == 0);
    CHECK(DecideAttempt(move, busy, 1000).step == AttemptStep::Retry);
    CHECK(DecideAttempt(move, busy, 1000).retry == 1100);
    CHECK(DecideAttempt(move, missing, 1000).step == AttemptStep::Retry);
    move.attempts = 2;
    CHECK(DecideAttempt(move, queued, 1000).retry == 6000);
    CHECK(DecideAttempt(move, busy, 1000).retry == 6000);
    move.story = true;
    CHECK(DecideAttempt(move, missing, 1000).step == AttemptStep::Retry);
    move.journey.order = TravelOrder::Settle;
    CHECK(DecideAttempt(move, missing, 1000).step == AttemptStep::Missing);
    move.story = false;
    CHECK(DecideAttempt(move, missing, 1000).step == AttemptStep::Retry);
    move.journey.order = TravelOrder::Deed;
    CHECK(DecideAttempt(move, missing, 1000).step == AttemptStep::Missing);
    CHECK(DecideAttempt(move, queued, 1000).step == AttemptStep::Own);
}

TEST_CASE("An aligned follower reports only after its leader's correction", "[travel][req:features/travel:R3]")
{
    Landing move{.journey = {.trip = ActionId{5}, .order = TravelOrder::Settle}, .attempts = 3, .retry = 6000};
    const auto retry = DecideAlignment(move, false, kRoom, 1200);
    CHECK(retry.step == AlignStep::Retry);
    CHECK(retry.retry == 1300);
    CHECK(retry.attempts == 0);
    const auto wait = DecideAlignment(move, true, {}, 1200);
    CHECK(wait.step == AlignStep::Wait);
    CHECK(wait.retry == move.retry);
    CHECK(wait.attempts == move.attempts);
    CHECK(DecideAlignment(move, true, kRoom, 1200).step == AlignStep::Report);
    move.journey.order = TravelOrder::Start;
    CHECK(DecideAlignment(move, true, kRoom, 1200).step == AlignStep::Stay);
}

TEST_CASE("A map refusal always says something and only the approved native move completes", "[travel]")
{
    CHECK(ExplainDenial(TravelConditions{}) == TravelBlock::Busy);
    CHECK(ExplainDenial({}) == TravelBlock::Busy);
    CHECK(ExplainDenial(TravelConditions{.airborne = true}) == TravelBlock::Air);

    TravelPass held{.step = TravelGateStep::Run, .number = 4};
    CHECK(DecideMoved({}, nullptr) == MovedStep::Forced);
    CHECK(DecideMoved({.number = 4}, &held) == MovedStep::Arrived);
    CHECK(DecideMoved({.number = 3}, &held) == MovedStep::Ignore);
    CHECK(DecideMoved({.number = 4}, nullptr) == MovedStep::Ignore);
    held.step = TravelGateStep::Wait;
    CHECK(DecideMoved({.number = 4}, &held) == MovedStep::Ignore);
}
