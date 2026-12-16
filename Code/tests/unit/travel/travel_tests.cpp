#include <array>
#include <catch2/catch.hpp>
#include <limits>
#include <travel/rules/Leash.h>
#include <travel/rules/Travel.h>
using namespace Coop;

TEST_CASE("Outdoor moves use the cells actually attached around the host, including negative edges",
          "[travel][req:features/travel:R1][req:features/travel:R2]")
{
    const Landscape map{7, {{-2, 0}, {-1, 0}, {0, 0}, {0, 2}}};
    const Destination here{7, {SubjectId{6}, 0}};
    TravelRequest request{.target = {7, {{}, -0.25f}}};
    REQUIRE(ValidDestination(request.target));
    CHECK_FALSE(ValidArrival(request.target));
    CHECK(ValidArrival({7, {GeneratedCell(7, -1, 0), -0.25f}}));
    CHECK_FALSE(ValidArrival({7, {GeneratedCell(8, -1, 0), -0.25f}}));
    CHECK_FALSE(ValidArrival({7, {GeneratedCell(7, 0, 0), -0.25f}}));
    CHECK_FALSE(ValidArrival({0, {GeneratedCell(7, -1, 0), -0.25f}}));
    CHECK_FALSE(ValidArrival({7, {SubjectId{0xff112233}, -0.25f}}));
    CHECK(GridCell(request.target.place) == TravelCell{-1, 0});
    CHECK(DecideDeparture(request, here, map) == TravelOrder::Start);
    request.event = TravelEvent::Depart;
    CHECK(DecideDeparture(request, here, map) == TravelOrder::Personal);
    request.target.place.x = -8192.f;
    CHECK(SameArea(map, here, request.target));
    request.target.place.x -= 0.5f;
    CHECK_FALSE(SameArea(map, here, request.target));
    request.target.place.x = 4096.f;
    CHECK_FALSE(SameArea(map, here, request.target));
    request.target.place.x = 0;
    request.target.place.y = 8192;
    CHECK(SameArea(map, here, request.target));
    request.target.space = 8;
    CHECK_FALSE(SameArea(map, here, request.target));
    request.target.place.x = std::numeric_limits<float>::infinity();
    CHECK_FALSE(ValidDestination(request.target));
    request.target.place.x = std::numeric_limits<float>::max();
    CHECK_FALSE(ValidDestination(request.target));
    CHECK_FALSE(ValidDestination({}));
    CHECK_FALSE(ValidDestination({0, {SubjectId{0xff000001}}}));
}

TEST_CASE("A local scripted move stays personal while a door and fast travel still take the party",
          "[travel][req:features/travel:R1]")
{
    const Destination here{0, {SubjectId{14}, 1}};
    TravelRequest request{.event = TravelEvent::Depart, .target = {0, {here.place.cell, 800}}};
    CHECK(DecideDeparture(request, here, {}) == TravelOrder::Personal);
    request.event = TravelEvent::Story;
    CHECK(DecideDeparture(request, here, {}) == TravelOrder::Story);
    const Journey vision{ActionId{14}, PlayerId{2}, 91, TravelOrder::Story, here};
    const TravelRequest landed{.event = TravelEvent::Arrived, .number = 91, .trip = vision.trip, .target = here};
    CHECK(LeadsArrival(vision, PlayerId{2}, landed));
    CHECK_FALSE(LeadsArrival(vision, PlayerId{3}, landed));
    request.event = TravelEvent::Door;
    CHECK(DecideDeparture(request, here, {}) == TravelOrder::Start);
    request.event = TravelEvent::Fast;
    CHECK(DecideDeparture(request, here, {}) == TravelOrder::Check);
    request.event = TravelEvent::Forced;
    CHECK(DecideDeparture(request, here, {}) == TravelOrder::Settle);
    request.event = TravelEvent::Gather;
    CHECK(DecideDeparture(request, here, {}) == TravelOrder::Settle);
}

TEST_CASE("One living player's ordinary fast travel restriction gives the party a reason",
          "[travel][req:features/travel:R1]")
{
    CHECK(CheckTravel({}) == TravelBlock::Busy);
    TravelConditions facts{.airborne = true};
    CHECK(CheckTravel(facts) == TravelBlock::Air);
    facts.airborne = false;
    facts.encumbered = true;
    CHECK(CheckTravel(facts) == TravelBlock::Weight);
    facts.encumbered = false;
    facts.damage = true;
    CHECK(CheckTravel(facts) == TravelBlock::Damage);
    facts.damage = false;
    facts.enemies = true;
    CHECK(CheckTravel(facts) == TravelBlock::Enemies);
    facts.enemies = false;
    facts.allowed = false;
    CHECK(CheckTravel(facts) == TravelBlock::Busy);
    facts.allowed = true;
    CHECK(CheckTravel(facts) == TravelBlock::None);
    facts.combat = true;
    CHECK(CheckTravel(facts) == TravelBlock::Combat);
    CHECK(TravelRefusal("Ada", TravelBlock::Combat).find("Ada") != std::string::npos);
}

TEST_CASE("A living combatant stops fast travel even at the last reply or a timeout",
          "[travel][fast-travel][party-combat][req:party/the-partys:R7][req:features/travel:R1]")
{
    constexpr PlayerId fighting{2}, waiting{3};
    constexpr std::array fighters{PlayerId{4}, fighting}; // Join order need not be player order.
    for (const auto pending : {PlayerId{}, waiting})
    {
        const auto blocked = DecideFastTravel(fighters, pending, 100, 10100);
        CHECK(blocked.order == TravelOrder::Refuse);
        CHECK(blocked.blocker == fighting);
        CHECK(blocked.block == TravelBlock::Combat);
    }
    CHECK(DecideFastTravel({}, {}, 100, 100).order == TravelOrder::Start);
    CHECK(DecideFastTravel({}, waiting, 100, 99).order == TravelOrder::Check);
    CHECK(DecideFastTravel({}, waiting, 100, 10099).order == TravelOrder::Check);
    const auto late = DecideFastTravel({}, waiting, 100, 10100);
    CHECK(late.order == TravelOrder::Refuse);
    CHECK(late.blocker == waiting);
    CHECK(late.block == TravelBlock::Busy);
}

TEST_CASE("The private leash gives two seconds of grace, ten to return and fifteen for a stuck move",
          "[travel][leash][req:features/travel:R2]")
{
    const Landscape grid{7, {{0, 0}}};
    Traveler guest{{}, true, Destination{7, {SubjectId{6}, -10}}};
    Leash leash{};
    const auto step = [&](uint64_t aNow) { return DecideLeash(leash, guest, grid, true, false, false, aNow); };
    CHECK(step(100) == LeashStep::Start);
    leash = {Leash::Phase::Grace, 100};
    CHECK(step(2099) == LeashStep::Wait);
    CHECK(step(2100) == LeashStep::Warn);
    leash = {Leash::Phase::Counting, 2100};
    CHECK(step(12099) == LeashStep::Wait);
    CHECK(step(12100) == LeashStep::Recall);
    CHECK(Countdown(2100, 2100) == 10);
    CHECK(Countdown(2100, 12099) == 1);
    CHECK(Countdown(2100, 12100) == 0);
    CHECK(DecideLeash(leash, guest, grid, false, false, false, 2500) == LeashStep::Clear);
    CHECK(DecideLeash(leash, guest, grid, true, false, true, 2500) == LeashStep::Clear);
    CHECK(DecideLeash(leash, guest, grid, false, true, false, 2500) == LeashStep::Recall);
    guest.here->place.x = 10;
    CHECK(step(2200) == LeashStep::Back);
    guest.here->place.x = -1;
    leash = {Leash::Phase::Returning, 12100};
    CHECK(step(27099) == LeashStep::Wait);
    CHECK(step(27100) == LeashStep::Recall);
    guest.alive = false;
    CHECK(step(27100) == LeashStep::Clear);
    guest.alive = true;
    guest.here->space = 0;
    CHECK(step(27100) == LeashStep::Clear);
    guest.here->space = 99;
    CHECK(step(27100) == LeashStep::Clear);
    guest.here.reset();
    CHECK(step(27100) == LeashStep::Clear);
    CHECK(DecideLeash({}, guest, grid, false, true, false, 27100) == LeashStep::Recall);
    guest.alive = false;
    CHECK(DecideLeash({}, guest, grid, false, true, false, 27100) == LeashStep::Clear);
}

TEST_CASE("Settling never revives a superseded trip or sends a follower through the same load twice",
          "[travel][req:features/travel:R1][req:features/travel:R3]")
{
    constexpr PlayerId leader{1}, other{2};
    const Destination room{0, {SubjectId{14}, 1}};
    Journey trip{ActionId{6}, leader, 3, TravelOrder::Start, room};
    CHECK(DecideOrder(trip, leader, {}, nullptr) == OrderStep::Lead);
    CHECK(DecideOrder(trip, other, {}, nullptr) == OrderStep::Follow);
    Landing move{trip, 1};
    CHECK(DecideLanding(move, room, 112) == TravelLandingStep::Wait);
    CHECK(DecideLanding(move, {}, 30100) == TravelLandingStep::Wait);
    trip.order = TravelOrder::Settle;
    trip.target.place.x += 4;
    CHECK(DecideOrder(trip, other, trip.trip, &move) == OrderStep::Settle);
    CHECK(DecideOrder(trip, other, ActionId{7}, nullptr) == OrderStep::Ignore);
    move.issued = 0;
    move.arrived = room;
    move.journey = trip;
    CHECK(DecideLanding(move, room, 120) == TravelLandingStep::Align);
    CHECK(DecideLanding(move, room, 120, true) == TravelLandingStep::Done);
    CHECK(DecideLanding(move, trip.target, 121) == TravelLandingStep::Done);
    move.journey.target.place.cell = SubjectId{15};
    move.attempts = 1;
    CHECK(DecideLanding(move, room, 130) == TravelLandingStep::Follow);
    CHECK(DecideLanding(move, room, 130, true) == TravelLandingStep::Follow);
    move.attempts = 2;
    move.retry = 5100;
    CHECK(DecideLanding(move, room, 131) == TravelLandingStep::Wait);
    CHECK(DecideLanding(move, room, 5100) == TravelLandingStep::Follow);
}

TEST_CASE("The loaded footprint includes corners and follows the host across the origin", "[travel][leash]")
{
    Landscape grid{7};
    for (int x = -2; x <= 2; ++x)
        for (int y = -2; y <= 2; ++y)
            grid.cells.push_back({x, y});
    const auto inside = [&](float x, float y) { return InLandscape(grid, {7, {SubjectId{4}, x, y, 50000.f}}); };
    CHECK(inside(12287.f, 12287.f));
    CHECK(inside(-8192.f, -8192.f));
    CHECK_FALSE(inside(12288.f, 0));
    CHECK_FALSE(inside(0, 12288.f));
    CHECK_FALSE(inside(-8193.f, 0));
    CHECK_FALSE(inside(0, -8193.f));
    for (auto& cell : grid.cells)
    {
        --cell.x;
        --cell.y;
    }
    CHECK(inside(8191.f, 8191.f));
    CHECK_FALSE(inside(8192.f, -1.f));
    CHECK(DecideLeash({}, {{}, true}, grid, true, false, false, 1) == LeashStep::Clear);
}

TEST_CASE("Only a pending player move needs a refusal and the refusal needs no destination",
          "[travel][req:features/travel:R1]")
{
    TravelRequest request{.event = TravelEvent::Door, .number = 4};
    CHECK(HoldsMove(request));
    request.event = TravelEvent::Depart;
    CHECK(HoldsMove(request));
    request.event = TravelEvent::Fast;
    CHECK(HoldsMove(request));
    request.number = 0;
    CHECK_FALSE(HoldsMove(request));
    request.number = 4;
    for (const auto event : {TravelEvent::Forced, TravelEvent::Here, TravelEvent::Arrived, TravelEvent::Checked,
                             TravelEvent::Denied, TravelEvent::Gather})
    {
        request.event = event;
        CHECK_FALSE(HoldsMove(request));
    }
    const PlayerId leader{3};
    Journey trip{ActionId{1}, leader, 4, TravelOrder::Refuse};
    CHECK(DecideOrder(trip, leader, {}, nullptr) == OrderStep::Refuse);
    trip.order = TravelOrder::Start;
    CHECK(DecideOrder(trip, leader, {}, nullptr) == OrderStep::Ignore);
}
