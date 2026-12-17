#include <array>
#include <catch2/catch.hpp>
#include <travel/rules/Members.h>
using namespace Coop;

namespace
{
constexpr PlayerId kHost{1}, kGuest{2}, kOther{3};
constexpr ActorLife kBody{SubjectId{20}, LifeId{1}};
const Destination kRoom{0, {SubjectId{14}, 1}};

TravelMember Guest()
{
    return {.player = {kBody, true, kRoom}, .last = 4};
}
} // namespace

TEST_CASE("Only a living guest already at the host follows it, and only the living join a vote",
          "[travel][req:features/travel:R1]")
{
    const TravelVote vote{{ActionId{9}, kHost}};
    const auto guest = DecideWelcome(kGuest, kHost, true, true, &vote);
    CHECK(guest.recall);
    CHECK(guest.vote);
    CHECK_FALSE(DecideWelcome(kGuest, kHost, true, false, nullptr).recall);
    CHECK_FALSE(DecideWelcome(kGuest, kHost, true, true, nullptr).vote);
    CHECK_FALSE(DecideWelcome(kHost, kHost, true, true, &vote).recall);
    const auto dead = DecideWelcome(kGuest, kHost, false, true, &vote);
    CHECK_FALSE(dead.recall);
    CHECK_FALSE(dead.vote);
}

TEST_CASE("A private scripted move names the guest's current life and a real place", "[travel][req:features/travel:R1]")
{
    const auto guest = Guest();
    GuestMove move{.player = kGuest, .body = kBody, .target = kRoom};
    CHECK(CanMoveGuest(move, kHost, &guest));
    CHECK_FALSE(CanMoveGuest(move, kGuest, &guest));
    CHECK_FALSE(CanMoveGuest(move, kHost, nullptr));
    move.body.life = LifeId{2};
    CHECK_FALSE(CanMoveGuest(move, kHost, &guest));
    move.body = kBody;
    move.target = {};
    CHECK_FALSE(CanMoveGuest(move, kHost, &guest));
}

TEST_CASE("A departing leader ends its own vote and settles only a trip still waiting for it",
          "[travel][req:features/travel:R1]")
{
    const TravelVote vote{{ActionId{9}, kGuest}};
    Journey trip{ActionId{8}, kGuest, 1, TravelOrder::Start, kRoom};
    CHECK(DecideLeave(kGuest, &vote, &trip).cancelVote);
    CHECK(DecideLeave(kGuest, nullptr, &trip).settleTrip);
    const auto follower = DecideLeave(kOther, &vote, &trip);
    CHECK_FALSE(follower.cancelVote);
    CHECK_FALSE(follower.settleTrip);
    trip.order = TravelOrder::Settle;
    CHECK_FALSE(DecideLeave(kGuest, nullptr, &trip).settleTrip);
}

TEST_CASE("A new life refuses its own vote, answers another's and a death stops being asked",
          "[travel][req:features/travel:R1]")
{
    auto guest = Guest();
    guest.joining = true;
    const TravelVote vote{{ActionId{9}, kHost}};
    CHECK_FALSE(DecideLifeChange(guest, kGuest, kBody, true, &vote).changed);
    CHECK(DecideLifeChange(guest, kGuest, kBody, true, &vote).joining);

    const ActorLife next{kBody.actor, LifeId{2}};
    const auto replaced = DecideLifeChange(guest, kGuest, next, true, &vote);
    CHECK(replaced.replaced);
    CHECK(replaced.joining);
    CHECK(replaced.voter == VoterStep::Ask);
    const auto dead = DecideLifeChange(guest, kGuest, kBody, false, &vote);
    CHECK(dead.changed);
    CHECK_FALSE(dead.replaced);
    CHECK_FALSE(dead.joining);
    CHECK(dead.voter == VoterStep::Drop);
    CHECK(DecideLifeChange(guest, kHost, next, true, &vote).voter == VoterStep::Refuse);
    CHECK(DecideLifeChange(guest, kGuest, next, true, nullptr).voter == VoterStep::Keep);
}

TEST_CASE("Walking updates a settled place and never overrides a move in progress", "[travel]")
{
    auto guest = Guest();
    const Location step{SubjectId{14}, 8};
    CHECK(WalkedTo(guest, step));
    CHECK_FALSE(WalkedTo(guest, {}));
    guest.sample = step;
    CHECK_FALSE(WalkedTo(guest, step));
    guest.sample.reset();
    guest.moving = ActionId{5};
    CHECK_FALSE(WalkedTo(guest, step));
    guest.moving = {};
    guest.joining = true;
    CHECK_FALSE(WalkedTo(guest, step));
    guest.joining = false;
    guest.player.here.reset();
    CHECK_FALSE(WalkedTo(guest, step));
}

TEST_CASE("A travel request needs the current life, the host and a newer number where it spends one",
          "[travel][authority][req:features/travel:R1]")
{
    auto guest = Guest();
    TravelDesk desk{.host = kHost, .hostHere = true, .leash = true};
    TravelRequest request{.body = kBody, .event = TravelEvent::Door, .number = 5, .target = kRoom};
    const auto step = [&](PlayerId aSender = kGuest) {
        return DecideRequest(request, aSender, &guest, desk, {}).step;
    };
    CHECK(step() == RequestStep::Depart);
    CHECK(DecideRequest(request, kGuest, nullptr, desk, {}).step == RequestStep::Decline);
    desk.hostHere = false;
    CHECK(step() == RequestStep::Decline);
    desk.hostHere = true;
    request.number = 4;
    CHECK(step() == RequestStep::Decline);
    request.number = 5;
    request.body.life = LifeId{2};
    CHECK(step() == RequestStep::Decline);
    request.body = kBody;

    request.event = TravelEvent::Story;
    CHECK(step() == RequestStep::Decline);
    CHECK(step(kHost) == RequestStep::Depart);

    request.event = TravelEvent::Here;
    CHECK(step() == RequestStep::Stand);
    guest.moving = ActionId{6};
    CHECK(step() == RequestStep::Ignore);
    guest.moving = {};

    request.event = TravelEvent::ToggleLeash;
    CHECK(step() == RequestStep::LeashOff);
    desk.leash = false;
    CHECK(step() == RequestStep::LeashOn);
    request.event = TravelEvent::LeashOff;
    CHECK(step() == RequestStep::LeashOff);
    request.number = 4;
    CHECK(step() == RequestStep::Ignore);

    request.event = TravelEvent::Denied;
    request.number = 5;
    CHECK(step() == RequestStep::Ignore);
    request.block = TravelBlock::Weight;
    CHECK(step() == RequestStep::Deny);
    guest.player.alive = false;
    CHECK(step() == RequestStep::Ignore);
}

TEST_CASE("Only the failed story leg or lone deed hands a guest to the join recall", "[travel][req:features/travel:R1]")
{
    auto guest = Guest();
    constexpr ActionId story{7}, deed{8};
    const TravelDesk desk{.host = kHost, .hostHere = true, .story = story};
    TravelRequest request{.body = kBody, .event = TravelEvent::Unreachable, .trip = story};
    const auto decide = [&](PlayerId aSender = kGuest) { return DecideRequest(request, aSender, &guest, desk, {}); };
    CHECK(decide().step == RequestStep::Ignore);
    guest.moving = story;
    guest.deed = deed;
    CHECK(decide(kHost).step == RequestStep::Ignore);
    const bool alive = GENERATE(true, false);
    guest.player.alive = alive;
    const auto failedStory = decide();
    CHECK(failedStory.step == RequestStep::EndStory);
    CHECK(failedStory.rejoin == alive);
    request.trip = deed;
    CHECK(decide().step == RequestStep::Ignore);
    guest.moving = {};
    const auto failedDeed = decide();
    CHECK(failedDeed.step == RequestStep::EndDeed);
    CHECK(failedDeed.rejoin == alive);
    request.trip = story;
    CHECK(decide().step == RequestStep::Ignore);
    request.trip = {};
    CHECK(decide().step == RequestStep::Ignore);
}

TEST_CASE("A vote counts each expected life once and the last clear answer waits for combat reports",
          "[travel][fast-travel][req:features/travel:R1]")
{
    const auto guest = Guest();
    TravelVote vote{{ActionId{9}, kHost}, 100, {{kGuest, kBody}}};
    const TravelDesk desk{.host = kHost, .hostHere = true, .vote = &vote};
    TravelRequest request{.body = kBody, .event = TravelEvent::Checked, .trip = vote.trip.trip};
    constexpr std::array fighting{kOther};
    CHECK(DecideRequest(request, kGuest, &guest, desk, {}).step == RequestStep::Clear);
    CHECK(DecideRequest(request, kGuest, &guest, desk, fighting).step == RequestStep::Fight);
    CHECK(DecideRequest(request, kOther, &guest, desk, {}).step == RequestStep::Ignore);
    request.block = TravelBlock::Air;
    CHECK(DecideRequest(request, kGuest, &guest, desk, fighting).step == RequestStep::Block);
    request.block = {};
    request.trip = ActionId{10};
    CHECK(DecideRequest(request, kGuest, &guest, desk, {}).step == RequestStep::Ignore);
    request.trip = vote.trip.trip;
    vote.waiting[kGuest].life = LifeId{2};
    CHECK(DecideRequest(request, kGuest, &guest, desk, {}).step == RequestStep::Ignore);

    vote.waiting = {{kOther, {}}, {kGuest, kBody}};
    const auto late = DecideTravelVote(vote, {}, 10100);
    CHECK(late.order == TravelOrder::Refuse);
    CHECK(late.blocker == kGuest);
    vote.waiting.clear();
    CHECK(DecideTravelVote(vote, {}, 100).order == TravelOrder::Start);
}

TEST_CASE("A leader already standing there settles the trip at once and followers start moving",
          "[travel][req:features/travel:R3]")
{
    TravelRequest request{.event = TravelEvent::Gather, .target = kRoom};
    const auto open = [&] { return PlanJourney(ActionId{10}, kHost, request, kRoom, {}); };
    const auto gather = open();
    CHECK(gather.trip.order == TravelOrder::Settle);
    CHECK(gather.landed);
    CHECK(gather.command == "/tpa");
    request.event = TravelEvent::Forced;
    const auto forced = open();
    CHECK(forced.trip.order == TravelOrder::Settle);
    CHECK(forced.landed);
    CHECK(forced.command.empty());
    request.event = TravelEvent::Door;
    CHECK(open().trip.order == TravelOrder::Start);
    CHECK_FALSE(open().landed);
    request.event = TravelEvent::Fast;
    CHECK(open().trip.fast);
    CHECK_FALSE(open().clearDeed);
    request.event = TravelEvent::Depart;
    CHECK(open().clearDeed);

    auto guest = Guest();
    guest.joining = true;
    guest.recall = ActionId{3};
    guest.returning = ReturnTrip{};
    const Destination target{0, {SubjectId{15}, 2}};
    Journey trip{ActionId{9}, kHost, 1, TravelOrder::Settle, target};
    const auto follower = JoinTrip(guest, kGuest, trip);
    CHECK(follower.moving == trip.trip);
    CHECK(follower.player.here == kRoom);
    CHECK_FALSE(follower.joining);
    CHECK_FALSE(follower.returning);
    CHECK(follower.recall == ActionId{});
    const auto leader = JoinTrip(guest, kHost, trip);
    CHECK(leader.moving == ActionId{});
    CHECK(leader.player.here == target);
    trip.order = TravelOrder::Start;
    CHECK(JoinTrip(guest, kHost, trip).moving == trip.trip);
}

TEST_CASE("Any party trip replaces a vote while a personal one replaces only the same player's",
          "[travel][req:features/travel:R1]")
{
    const TravelVote vote{{ActionId{9}, kHost}};
    CHECK_FALSE(ReplacesVote(TravelOrder::Start, kGuest, nullptr));
    CHECK(ReplacesVote(TravelOrder::Start, kGuest, &vote));
    CHECK_FALSE(ReplacesVote(TravelOrder::Personal, kGuest, &vote));
    CHECK(ReplacesVote(TravelOrder::Personal, kHost, &vote));
}

TEST_CASE("Each arrival is matched to the move it ends", "[travel][authority][req:features/travel:R3]")
{
    auto guest = Guest();
    Journey trip{ActionId{9}, kGuest, 5, TravelOrder::Start, kRoom, true};
    TravelRequest report{.event = TravelEvent::Arrived, .number = 5, .trip = trip.trip, .target = kRoom, .hours = 3.f};
    CHECK(DecideArrival(guest, kGuest, report, &trip).step == ArrivalStep::Ignore);
    guest.moving = trip.trip;
    const auto led = DecideArrival(guest, kGuest, report, &trip);
    CHECK(led.step == ArrivalStep::Led);
    CHECK(led.hours == 3.f);
    trip.fast = false;
    CHECK(DecideArrival(guest, kGuest, report, &trip).hours == 0.f);
    CHECK(DecideArrival(guest, kOther, report, &trip).step == ArrivalStep::Landed);
    CHECK(DecideArrival(guest, kGuest, report, nullptr).step == ArrivalStep::Ignore);
    report.number = 4;
    CHECK(DecideArrival(guest, kGuest, report, &trip).step == ArrivalStep::Ignore);

    guest.recall = ActionId{6};
    report.trip = guest.recall;
    CHECK(DecideArrival(guest, kGuest, report, &trip).step == ArrivalStep::Ignore);
    report.number = 0;
    CHECK(DecideArrival(guest, kGuest, report, &trip).step == ArrivalStep::Recalled);

    guest.returning = ReturnTrip{{ActionId{7}, kHost, 0, TravelOrder::Recall, kRoom}};
    report.trip = ActionId{7};
    CHECK(DecideArrival(guest, kGuest, report, &trip).step == ArrivalStep::Returned);
    report.target.place.x += 50;
    CHECK(DecideArrival(guest, kGuest, report, &trip).step == ArrivalStep::Ignore);
    report.target = kRoom;
    guest.returning->landed = true;
    CHECK(DecideArrival(guest, kGuest, report, &trip).step == ArrivalStep::Ignore);
    report.target = {};
    CHECK(DecideArrival(guest, kGuest, report, &trip).step == ArrivalStep::Ignore);
}

TEST_CASE("A vote keeps the camera still but blocks a private return", "[travel][req:features/travel:R1]")
{
    auto guest = Guest();
    const TravelVote vote;
    CHECK_FALSE(InTransit(&guest));
    CHECK(InTransit(nullptr));
    CHECK(SettledPlace(&guest, nullptr) == kRoom);
    CHECK_FALSE(SettledPlace(&guest, &vote));
    CHECK_FALSE(SettledPlace(nullptr, nullptr));
    guest.returning = ReturnTrip{};
    CHECK(InTransit(&guest));
    CHECK(SettledPlace(&guest, nullptr) == kRoom);
    guest.returning->landed = true;
    CHECK_FALSE(InTransit(&guest));
    for (auto* pending : {&guest.moving, &guest.recall})
    {
        *pending = ActionId{5};
        CHECK(InTransit(&guest));
        CHECK_FALSE(SettledPlace(&guest, nullptr));
        *pending = {};
    }
    guest.joining = true;
    CHECK(InTransit(&guest));
    CHECK_FALSE(SettledPlace(&guest, nullptr));
    guest.joining = false;
    guest.player.here.reset();
    CHECK(InTransit(&guest));
    CHECK_FALSE(SettledPlace(&guest, nullptr));
}

TEST_CASE("The host's land is read at a crossing, once after streaming and at the next leash deadline",
          "[travel][leash][req:features/travel:R2]")
{
    auto host = Guest();
    const TravelVote vote;
    CHECK(CanKeepTogether(&host, nullptr));
    CHECK_FALSE(CanKeepTogether(&host, &vote));
    CHECK_FALSE(CanKeepTogether(nullptr, nullptr));
    host.player.here.reset();
    CHECK_FALSE(CanKeepTogether(&host, nullptr));

    const Destination outside{7, {SubjectId{6}}};
    const auto crossed = DecideSurvey(outside, SubjectId{5}, 7, {}, 100);
    CHECK(crossed.read);
    CHECK(crossed.again == 1100);
    const auto early = DecideSurvey(outside, SubjectId{6}, 7, 1100, 1099);
    CHECK_FALSE(early.read);
    CHECK(early.again == 1100);
    const auto settled = DecideSurvey(outside, SubjectId{6}, 7, 1100, 1100);
    CHECK(settled.read);
    CHECK_FALSE(settled.again);
    CHECK_FALSE(DecideSurvey(kRoom, SubjectId{6}, 7, {}, 100).again);

    const Leash counting{Leash::Phase::Counting, 100};
    CHECK(SurveyBy({}, counting) == 10100);
    CHECK(SurveyBy(200, counting) == 200);
    CHECK(SurveyBy(20000, counting) == 10100);
    CHECK(SurveyBy(200, {}) == 200);

    auto guest = Guest();
    guest.since = 100;
    CHECK_FALSE(ReturnExpired(guest, 40000));
    guest.returning = ReturnTrip{};
    CHECK_FALSE(ReturnExpired(guest, 30099));
    CHECK(ReturnExpired(guest, 30100));
    guest.returning->landed = true;
    CHECK_FALSE(ReturnExpired(guest, 30100));
}
