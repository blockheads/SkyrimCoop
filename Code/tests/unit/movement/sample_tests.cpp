#include <animation/rules/Replay.h>
#include <catch2/catch.hpp>
#include <core/rules/Location.h>
#include <core/rules/Playback.h>
#include <movement/rules/Motion.h>
using namespace Coop;

TEST_CASE("A copy whose next snapshot is late carries on its way a little, then holds", "[copy-clock]")
{
    const ActorSample first{{}, {}, 1000, {SubjectId{2}}};
    auto second = first;
    second.tick = 1100;
    second.place.x = 10;
    CHECK(Interpolate(first, second, 1150).x == Approx(15));
    CHECK(Interpolate(first, second, 1500).x == Approx(20));
    second.place.z = -30;
    second.place.grounded = false;
    CHECK(Interpolate(first, second, 1150).z == Approx(-30));
    second.place.lying = true;
    CHECK(Interpolate(first, second, 1150).x == Approx(10));
}

TEST_CASE("A backward playback clock cannot rewind a frame and a gap rejects dependent graph work",
          "[copy-clock][animation]")
{
    const auto initial = AdvanceClock({}, 1000, {});
    CHECK(AdvanceClock(initial, 800, {}).tick == initial.tick);
    const StreamPosition current{{{{SubjectId{2}, LifeId{1}}, 8}, 12, 7}, 1000};
    GraphRun run{current.next, {{GraphOperation::Update, 1000, 0.016f}}};
    CHECK(DecideRun(&current, run).step == Feed::Append);
    ++run.first.operation;
    const auto gap = DecideRun(&current, run);
    CHECK(gap.step == Feed::Interrupt);
    run.first = gap.after.next;
    CHECK(DecideRun(&gap.after, run).step == Feed::Reject);
    run.first = current.next;
    run.inputs.front().step = -0.5f;
    CHECK(DecideRun(&current, run).step == Feed::Reject);
}

TEST_CASE("The final sample is exact even over the full tick range", "[copy-step][copy-clock]")
{
    const ActorSample start{{}, {}, 0, {SubjectId{2}}};
    const ActorSample end{{}, {}, UINT64_MAX, {SubjectId{2}, 24}};
    CHECK(Interpolate(start, end, end.tick) == end.place);
}

TEST_CASE("A player's movement waits for the current grant and closes with one reliable rest", "[movement]")
{
    const PlayerId owner{2};
    const ActorLife body{SubjectId{10}, LifeId{2}};
    const Location start{SubjectId{23}, 12};
    const auto first = RecordMovement(body, owner, nullptr, {}, start, 10);
    REQUIRE(first);
    CHECK(first->edit == MotionChange::Start);
    CHECK_FALSE(RecordMovement(body, owner, nullptr, first, start, 25));
    MotionState active{{body, ActionId{8}, 10, start}, owner};
    auto next = start;
    next.x += 6;
    const auto walk = RecordMovement(body, owner, &active, first, next, 40);
    REQUIRE(walk);
    CHECK_FALSE(walk->edit);
    CHECK_FALSE(RecordMovement(body, owner, &active, walk, next, 45));
    const auto rest = RecordMovement(body, owner, &active, walk, next, 210);
    REQUIRE(rest);
    CHECK(rest->edit == MotionChange::Rest);
    CHECK_FALSE(RecordMovement(body, owner, &active, rest, start, 220));
    active.resting = true;
    active.latest = rest->sample;
    active.latest.action = ActionId{9};
    CHECK_FALSE(RecordMovement(body, owner, &active, rest, next, 230));
    next.cell = SubjectId{7};
    const auto jump = RecordMovement(body, owner, &active, rest, next, 250);
    REQUIRE(jump);
    CHECK(jump->edit == MotionChange::Teleport);
    CHECK_FALSE(RecordMovement(body, PlayerId{5}, &active, rest, next, 300));
}

TEST_CASE("A step over an outdoor border is a step, a door or a city gate is an arrival", "[movement][cells]")
{
    const Location here{GeneratedCell(0x3c, 0, 0), 4090, 100};
    const Location over{GeneratedCell(0x3c, 1, 0), 4100, 100};
    CHECK(Adjoins(here, over, false));
    CHECK_FALSE(ArrivesAt(here, over, true));
    CHECK(ArrivesAt(here, {over.cell, 4200, 100}, true));
    CHECK(CallFor(here, over, true, true) == PlaceCall::SetPosition);
    CHECK(CallFor(here, over, true, false) == PlaceCall::MoveTo); // SetPosition changes the cell of a drawn body only.
    CHECK(CallFor(here, over, false, true) == PlaceCall::MoveTo);
    CHECK(CallFor(here, here, false, false) == PlaceCall::SetPosition);
    // A city's worldspace has Tamriel's coordinates: without Skyrim's word its gate is an arrival.
    CHECK(ArrivesAt(here, over));
    CHECK(ArrivesAt(here, {SubjectId{0x1a273}, 4090, 100}));
    CHECK_FALSE(Adjoins(here, {GeneratedCell(0x3c, 2, 0), 8200, 100}, false));

    const ActorLife body{SubjectId{1}, LifeId{1}};
    const ActorSample first{body, {}, 100, here}, second{body, {}, 200, over};
    CHECK(Interpolate(first, second, 150).cell == here.cell);
    CHECK(Interpolate(first, second, 150).x == 4095.f);
    CHECK(Interpolate(first, second, 180).cell == over.cell);

    const ActorKey key{WorldId{1}, body, 10, 5, 6};
    const MotionState walk{second, PlayerId{1}};
    const Representation row{{PlayerId{1}, true, ActorReport{body}}, key};
    Controller seen{key, here};
    CHECK(DecideStep(key.world, PlayerId{2}, walk, &row, seen, over, false, true) == TravelStep::Drive);
    CHECK(DecideStep(key.world, PlayerId{2}, walk, &row, seen, over, false, false) == TravelStep::Place);
    // A copy without its model walks nowhere. Placing it is what lets Skyrim build one.
    const ActorKey bare{key.world, body, 10, 5};
    const Representation unbuilt{row.record, bare};
    CHECK(DecideStep(key.world, PlayerId{2}, walk, &unbuilt, Controller{bare, here}, over, false, true) ==
          TravelStep::Place);
}

TEST_CASE("A change of cell without a teleport is refused when either side is indoors", "[movement][cells]")
{
    const PlayerId guest{2}, host{1};
    const ActorLife body{SubjectId{1}, LifeId{1}};
    // An interior's positions fall in the outdoor grid too, so two of them can look like neighbours.
    const Location room{SubjectId{0x165a8}, 4090, 100}, other{SubjectId{0x1605e}, 4100, 100};
    const Location street{GeneratedCell(0x1a26f, 1, 0), 4100, 100};
    const MotionState track{{body, ActionId{3}, 100, room}, guest};
    const ActorRole role{body, guest, true};
    for (const auto& next : {other, street})
    {
        const ActorSample sample{body, ActionId{3}, 120, next};
        CHECK_FALSE(Adjoins(room, next, true));
        CHECK_FALSE(AcceptSample(&track, guest, sample, true));
        CHECK_FALSE(RestBody(&track, guest, host, {MotionChange::Rest, sample}, true));
        CHECK_FALSE(DecideMotion(&role, &track, guest, {MotionChange::Rest, sample}, true));
        CHECK(DecideMotion(&role, &track, guest, {MotionChange::Teleport, sample}, true));
        auto lying = next;
        lying.lying = true;
        CHECK_FALSE(RecordFall(guest, track, {}, lying, 120, true));
    }
    CHECK(AcceptSample(&track, guest, {body, ActionId{3}, 120, {room.cell, 4100, 100}}, false));
}

TEST_CASE("Movement samples retain spacing across clock origins", "[copy-clock]")
{
    const auto idle = ObserveStamp({}, {31000}, {1000});
    const auto live = ObserveStamp(idle, {32000}, {32000});
    CHECK(live.Local({32100}).value == 32100);
    CHECK(ClockOrigin{{2000}, {1960}}.Local({1980}).value == 1980);
    CHECK(ClockOrigin{{2000}, {202000}}.Local({202020}).value == 2020);
    CHECK(ClockOrigin{{202000}, {2000}}.Local({2020}).value == 202020);
    CHECK(ClockOrigin{{2000}, {202000}}.Local({201990}).value == 1990);
    CHECK(ClockOrigin{{2000}, {202000}}.Local({10}).value == 0);
    CHECK(ClockOrigin{{202000}, {2000}}.Local({UINT64_MAX}).value == UINT64_MAX);
}

TEST_CASE("A driver's horse bobbing in place still sends its height", "[mounts][bank][copy-step]")
{
    const ActorLife horse{SubjectId{7}, LifeId{1}};
    const ActorLife rider{SubjectId{9}, LifeId{1}};
    const Location bank{SubjectId{8}, 19213, -46008, -253};
    const MotionState track{{horse, ActionId{1}, 300, bank}, PlayerId{2}, false, rider};
    auto raised = bank;
    raised.z += 15;
    const auto up = RecordMovement(horse, track.writer, &track, {}, raised, 320);
    REQUIRE(up);
    CHECK_FALSE(up->edit);
    CHECK(up->sample.place == raised);
    const auto down = RecordMovement(horse, track.writer, &track, up, bank, 340);
    REQUIRE(down);
    CHECK_FALSE(down->edit);
    CHECK(down->sample.place == bank);
}

TEST_CASE("The ground at the saddle is not the passenger's landing", "[mounts][slide][copy-step]")
{
    const ActorLife body{SubjectId{14}, LifeId{1}};
    const Location seat{SubjectId{1}, 10, 0, -18};
    const PassengerSeat last{body, seat, 1000};
    auto at = seat;
    at.z = -38;
    CHECK(LeavingSeat(last, body, at, 1400));
    CHECK_FALSE(LeavingSeat(last, {body.actor, LifeId{2}}, at, 1400));
    CHECK_FALSE(LeavingSeat(last, body, at, 4000));
    at.z = -120;
    at.grounded = false;
    CHECK(LeavingSeat(last, body, at, 1600));
    at.grounded = true;
    CHECK_FALSE(LeavingSeat(last, body, at, 1700));
    at = seat;
    at.lying = true;
    CHECK_FALSE(LeavingSeat(last, body, at, 1400));
    at = seat;
    at.cell = SubjectId{2};
    CHECK_FALSE(LeavingSeat(last, body, at, 1400));
}

TEST_CASE("Landing tolerates controller rounding and rest still steps the capsule", "[copy-step]")
{
    const ActorLife body{SubjectId{1}, LifeId{1}};
    const ActorKey key{WorldId{1}, body, 10, 5, 6};
    const PlayerId here{2};
    const Location target{SubjectId{4}, 120, 15, 70};
    const MotionState rest{{body, {}, 80, target}, PlayerId{1}, true};
    const Representation row{{PlayerId{1}, true, ActorReport{body}}, key, false};
    Controller seen{key, target};
    seen.place.grounded = false;
    seen.place.x += 0.04f;
    CHECK(Reached(seen.place, target));
    CHECK(DecideStep(key.world, here, rest, &row, seen, target, false, false) == TravelStep::Drive);
    seen.place.x += 65;
    CHECK_FALSE(Reached(seen.place, target));
    CHECK(DecideStep(key.world, here, rest, &row, seen, target, false, false) == TravelStep::Place);
    ++seen.key.registration;
    CHECK(DecideStep(key.world, here, rest, &row, seen, target, false, false) == TravelStep::Hold);
}

TEST_CASE("A copy in a cell this game has detached stands where it was put", "[copy-step][spawn-loading][cells]")
{
    // 37171 builds no controller outside an attached cell, so no fit is coming.
    const ActorKey key{WorldId{1}, {SubjectId{1}, LifeId{1}}, 10, 5, 6};
    const Location target{GeneratedCell(0x3c, 0, 0), 4000, 100, 70};
    const Controller detached{key, target, false, false, false};
    CHECK(StandsAt(detached, key, target, false, false));
    CHECK_FALSE(StandsAt(detached, key, target, false, true));
    // Still only this model's body, on its target.
    auto rebuilt = key;
    ++rebuilt.model;
    CHECK_FALSE(StandsAt(Controller{rebuilt, target, false, false, false}, key, target, false, false));
    CHECK_FALSE(StandsAt(Controller{key, {target.cell, 4200, 100, 70}, false, false, false}, key, target, false, false));
    CHECK_FALSE(StandsAt(std::nullopt, key, target, false, false));
}

TEST_CASE("Only a live copy of another driver's airborne horse keeps its height between placements",
          "[mounts][airborne-ride][req:features/movement:E2]")
{
    const ActorLife horse{SubjectId{711}, LifeId{2}}, rider{SubjectId{8}, LifeId{1}};
    const ActorKey key{WorldId{1}, horse, 10, 5, 6};
    const PlayerId host{1}, guest{2};
    Location goal{SubjectId{4}, 120, 15, 70};
    goal.grounded = false;
    MotionState ride{{horse, {}, 80, goal}, host, false, rider};
    const Representation row{{host, false, ActorReport{horse}}, key};
    Controller seen{key, goal};
    CHECK(DecideStep(key.world, guest, ride, &row, seen, goal, true, false) == TravelStep::AirborneRide);
    CHECK(DecideStep(key.world, guest, ride, &row, seen, goal, false, false) == TravelStep::AirborneRide);
    CHECK(DecideStep(key.world, host, ride, &row, seen, goal, false, false) == TravelStep::Hold);
    seen.ragdolled = true;
    CHECK(DecideStep(key.world, guest, ride, &row, seen, goal, true, false) == TravelStep::Hold);
    seen.ragdolled = false;
    ++seen.key.registration;
    CHECK(DecideStep(key.world, guest, ride, &row, seen, goal, true, false) == TravelStep::Hold);
    seen.key = key;
    ride.driver = {};
    CHECK(DecideStep(key.world, guest, ride, &row, seen, goal, false, false) == TravelStep::Hold);
}

TEST_CASE("A copy still getting up where its owner stands turns with it and is not placed",
          "[physics][rising][req:features/physics:E8]")
{
    const ActorLife body{SubjectId{711}, LifeId{2}};
    const ActorKey key{WorldId{1}, body, 10, 5, 6};
    const PlayerId host{1}, guest{2};
    Location goal{SubjectId{4}, 120, 15, 70};
    const Representation row{{host, false, ActorReport{body}}, key};
    Controller seen{key, goal};
    seen.place.yaw = 2;
    seen.ragdolled = true;
    const auto step = [&] {
        return DecideStep(key.world, guest, {{body, {}, 80, goal}, host}, &row, seen, goal, true, false);
    };
    CHECK(step() == TravelStep::Drive);
    goal.grounded = false;
    CHECK(step() == TravelStep::Hold);
    goal.grounded = true;
    goal.x += 20;
    CHECK(step() == TravelStep::Place);
}

TEST_CASE("A ride stops on the bank only after two ground targets at the same spot",
          "[mounts][stopped-ride][req:features/movement:E3]")
{
    const Location goal{SubjectId{4}, 120, 15, 70};
    auto prior = goal;
    prior.z -= 0.2f;
    CHECK(StoppedRide(prior, goal));
    prior.x += 0.1f;
    CHECK_FALSE(StoppedRide(prior, goal));
    prior = goal;
    prior.grounded = false;
    CHECK_FALSE(StoppedRide(prior, goal));
    CHECK_FALSE(StoppedRide(goal, prior));
    prior = goal;
    prior.cell = SubjectId{5};
    CHECK_FALSE(StoppedRide(prior, goal));
}

TEST_CASE("A copy's capsule collides as its owner's does once the copy is out of its own seat",
          "[copy-step][furniture][req:features/movement:R2]")
{
    Location target{SubjectId{4}, 120, 15, 70};
    Controller seen{{WorldId{1}, {SubjectId{8}, LifeId{1}}, 10, 5, 6}, target};
    CHECK(PlaceFor(target, seen) == target);
    seen.seated = true;
    CHECK_FALSE(PlaceFor(target, seen).collides);
    target.collides = false;
    seen.seated = false;
    CHECK(PlaceFor(target, seen) == target);
}

TEST_CASE("A copy waiting to be drawn stands where Skyrim has it now", "[copy-step][spawn-loading][cells]")
{
    const ActorLife body{SubjectId{1}, LifeId{1}};
    const ActorKey key{WorldId{1}, body, 10, 5, 6};
    const Location target{GeneratedCell(0x3c, 0, 0), 4000, 100, 70};
    // Landed where Motion put it, within the controller's rounding and the walking lead.
    CHECK(StandsAt(Controller{key, target}, key, target, false, true));
    CHECK(StandsAt(Controller{key, {target.cell, 4040, 100, 70}}, key, target, false, true));
    // Fitted clear of this player on entering high process (37618): Motion places it again first.
    CHECK_FALSE(StandsAt(Controller{key, {target.cell, 4084, 100, 70}}, key, target, false, true));
    // On foot over an outdoor border, a step into the next cell is where it stands; a door is not.
    const Location edge{target.cell, 4090, 100, 70};
    const Location over{GeneratedCell(0x3c, 1, 0), 4100, 100, 70};
    CHECK(StandsAt(Controller{key, edge}, key, over, true, true));
    CHECK_FALSE(StandsAt(Controller{key, edge}, key, over, false, true));
    // Nothing to read, no controller yet (37618 has still to fit it), or another model's: nothing has landed yet.
    CHECK_FALSE(StandsAt(std::nullopt, key, target, false, true));
    CHECK_FALSE(StandsAt(Controller{key, target, false, false, false}, key, target, false, true));
    auto rebuilt = key;
    ++rebuilt.graph;
    CHECK(StandsAt(Controller{rebuilt, target}, key, target, false, true));
    ++rebuilt.model;
    CHECK_FALSE(StandsAt(Controller{rebuilt, target}, key, target, false, true));
}

TEST_CASE("A registered copy without 3D can change cells but cannot step", "[copy-step]")
{
    const ActorLife body{SubjectId{8}, LifeId{1}};
    const ActorKey key{WorldId{1}, body, 10, 5};
    const PlayerId here{2};
    const Location goal{SubjectId{3}, 5, 30, 80};
    const MotionState motion{{body, {}, 80, goal}, PlayerId{1}};
    const Representation row{{PlayerId{1}, true, ActorReport{body}}, key};
    Controller seen{key, goal};
    CHECK(DecideStep(key.world, here, motion, &row, seen, goal, false, false) == TravelStep::Hold);
    seen.place.cell = SubjectId{4};
    CHECK(DecideStep(key.world, here, motion, &row, seen, goal, true, false) == TravelStep::Place);
    ++seen.key.registration;
    CHECK(DecideStep(key.world, here, motion, &row, seen, goal, true, false) == TravelStep::Hold);
}

TEST_CASE("This game's own actor without 3D is placed once, with no registration", "[copy-step][mounts]")
{
    const ActorLife horse{SubjectId{0x68d74}, LifeId{1}};
    const ActorKey bare{WorldId{1}, horse, 0x68d74};
    const PlayerId here{1};
    const Location goal{SubjectId{3}, 5, 30, 80};
    const MotionState rest{{horse, {}, 0, goal}, here, true};
    Representation row{{here, false, ActorReport{horse}}};
    Controller seen{bare, {SubjectId{4}, 900, 1, 2}};
    CHECK(DecideStep(bare.world, here, rest, &row, seen, goal, true, false) == TravelStep::Place);
    CHECK(DecideStep(bare.world, here, rest, &row, seen, goal, false, false) == TravelStep::Hold);
    // Outdoors off the loaded grid a persistent reference has a position and no cell.
    seen.place = {{}, goal.x, goal.y, goal.z};
    CHECK(DecideStep(bare.world, here, rest, &row, seen, goal, true, false) == TravelStep::Hold);
    seen.place.x += 40;
    CHECK(DecideStep(bare.world, here, rest, &row, seen, goal, true, false) == TravelStep::Place);
    // A model with no registration is still being set up, and another game's actor needs its copy.
    seen.key.model = 7;
    CHECK(DecideStep(bare.world, here, rest, &row, seen, goal, true, false) == TravelStep::Hold);
    seen.key = bare;
    row.record.owner = PlayerId{2};
    row.binding = bare;
    CHECK(DecideStep(bare.world, here, rest, &row, seen, goal, true, false) == TravelStep::Hold);
}

TEST_CASE("An older movement snapshot cannot reopen a closed action", "[movement][travel]")
{
    const ActorLife body{SubjectId{10}, LifeId{3}};
    const MotionState current{{body, ActionId{4}, 100, {SubjectId{3}, 5}}, PlayerId{1}};
    auto next = current;
    CHECK(AcceptMotion(nullptr, current));
    CHECK_FALSE(AcceptMotion(&current, next));
    next.latest.action = ActionId{3};
    ++next.latest.tick;
    CHECK_FALSE(AcceptMotion(&current, next));
    next.latest.action = ActionId{5};
    next.latest.tick = 0;
    CHECK(AcceptMotion(&current, next));
}

TEST_CASE("A pose changing hands starts the next writer's sequence afresh", "[movement][copy-clock]")
{
    const ActorLife horse{SubjectId{10}, LifeId{1}};
    const ActorLife rider{SubjectId{11}, LifeId{2}};
    const PlayerId host{1}, guest{2};
    const ActorRole npc{horse, host}, player{rider, guest, true};
    const MotionState ride{{horse, ActionId{4}, 120001, {SubjectId{3}, 5}}, host};
    CHECK_FALSE(DecideHandoff(player, npc, ride));
    auto stale = ride;
    stale.latest.body.life = LifeId{99};
    CHECK_FALSE(DecideHandoff(npc, player, stale));
    const auto handed = DecideHandoff(npc, player, ride);
    REQUIRE(handed);
    CHECK_FALSE(DecideHandoff(npc, player, *handed));
    auto first = handed->latest;
    first.tick = 200;
    CHECK(AcceptSample(&*handed, guest, first, false));
    CHECK_FALSE(AcceptSample(&*handed, host, ride.latest, false));
    const auto rest = EndDrive({ride.latest, guest, false, rider}, rider, host);
    REQUIRE(rest);
    CHECK(DecideMotion(&npc, &*rest, host, {MotionChange::Start, first}, false));
    const auto loaded = RestoreMotion(npc, ride, host);
    REQUIRE(loaded);
    CHECK(loaded->latest.tick == 0);
}

TEST_CASE("Placement needs a resolved reference but does not require a temporary one", "[copy-step]")
{
    constexpr ActorLife body{SubjectId{0x13486}, LifeId{4}};
    const PlayerId host{1}, here{2};
    const Location goal{SubjectId{3}, 96, 0, 0};
    const MotionState motion{{body, {}, 80, goal}, host};
    Controller seen{{WorldId{1}, body, 0x13486, 5, 1}, {goal.cell}};
    Representation row{{host, false, ActorReport{body}}, seen.key};
    CHECK(DecideStep(seen.key.world, here, motion, &row, seen, goal, false, false) == TravelStep::Place);
    seen.key.form = 0;
    row.binding = seen.key;
    CHECK(DecideStep(seen.key.world, here, motion, &row, seen, goal, false, false) == TravelStep::Hold);
}

TEST_CASE("A fall follows the starter's ragdoll until a quiet interval or a drag", "[kill-move][movement]")
{
    const PlayerId owner{4};
    const ActorLife body{SubjectId{1}, LifeId{3}};
    Location place{SubjectId{12}, 20};
    MotionState track{{body, ActionId{12}, 300, place}, owner};
    CHECK_FALSE(RecordFall(owner, track, {}, place, 700, false));
    place.lying = true;
    const auto first = RecordFall(owner, track, {}, place, 710, false);
    REQUIRE(first);
    CHECK_FALSE(first->edit);
    place.x += 80;
    const auto moved = RecordFall(owner, track, first, place, 730, false);
    REQUIRE(moved);
    CHECK_FALSE(moved->edit);
    CHECK_FALSE(RecordFall(owner, track, moved, place, 830, false));
    CHECK_FALSE(RecordFall(owner, track, moved, place, 1729, false));
    place.x += 2;
    const auto bounced = RecordFall(owner, track, moved, place, 1730, false);
    REQUIRE(bounced);
    CHECK_FALSE(bounced->edit);
    CHECK_FALSE(RecordFall(owner, track, bounced, place, 2729, false));
    CHECK_FALSE(RecordFall(PlayerId{2}, track, bounced, place, 2730, false));
    const auto rest = RecordFall(owner, track, bounced, place, 2730, false);
    REQUIRE(rest);
    CHECK(rest->edit == MotionChange::Rest);
    CHECK_FALSE(RecordFall(owner, track, rest, place, 3900, false));
    track.driver = {SubjectId{2}, LifeId{4}};
    CHECK_FALSE(RecordFall(owner, track, bounced, place, 3900, false));
}

TEST_CASE("A dead player landing places the resting body even when the host already owns its motion",
          "[travel][movement][req:features/spectating:R3]")
{
    const PlayerId host{1};
    const ActorRole guest{{SubjectId{3}, LifeId{5}}, PlayerId{2}, true, false};
    const MotionState old{{guest.body, ActionId{4}, 900, {SubjectId{5}}}, host, true};
    auto landing = old;
    landing.latest.place.cell = SubjectId{6};
    const auto result = RestoreMotion(guest, landing, host);
    REQUIRE(result);
    CHECK(result->latest.place.lying);
    CHECK(PlaceOnReceipt(&old, *result, host));
    CHECK(PlaceFall(*result, host, true));
    CHECK_FALSE(PlaceFall(*result, host, false));
}

TEST_CASE("Only an unconsumed fall or rest can place a dead actor", "[kill-move][movement]")
{
    const ActorLife body{SubjectId{23}, LifeId{9}};
    const PlayerId writer{2}, host{1};
    MotionState fall{{body, ActionId{7}, 100, {SubjectId{43}}}, writer};
    CHECK_FALSE(PlaceFall(fall, host, true));
    fall.latest.place.lying = true;
    CHECK(PlaceFall(fall, host, true));
    CHECK_FALSE(PlaceFall(fall, writer, true));
    CHECK_FALSE(PlaceFall(fall, host, false));
    fall.driver = {SubjectId{2}, LifeId{4}};
    CHECK_FALSE(PlaceFall(fall, host, true));
    fall.driver = {};
    fall.resting = true;
    fall.writer = host;
    CHECK(PlaceFall(fall, host, true));
    CHECK_FALSE(PlaceFall(fall, host, false));

    const ActorKey key{WorldId{1}, body, 20, 5, 1};
    Representation row{{host, true, ActorReport{body}}, key};
    row.record.actor.state.dead = true;
    const Controller seen{key, {SubjectId{43}}};
    CHECK(DecideStep(key.world, writer, fall, &row, seen, fall.latest.place, true, false) == TravelStep::Hold);
}

TEST_CASE("A walking goal from before a pair never moves its body, only an attacker's slide does",
          "[movement][kill-move][req:features/kill-moves:E4]")
{
    CHECK(KeepsToClip(true, false));
    CHECK_FALSE(KeepsToClip(true, true));
    CHECK_FALSE(KeepsToClip(false, false));
}

TEST_CASE("Only another game's copy, in the same life, stands up where it lay", "[movement][knock]")
{
    const ActorLife body{SubjectId{7}, LifeId{2}};
    const MotionState walk{{body, ActionId{4}, 100, {SubjectId{17}, 10, 20}}, PlayerId{1}};
    BodySample standing{{body.actor, body.life}, ActionId{9}, 400, BodyPhase::Standing, {SubjectId{17}, 90, 80}};
    standing.root.lying = true;
    const auto up = StandUp(&walk, PlayerId{2}, standing);
    REQUIRE(up);
    CHECK(up->latest.place == Location{SubjectId{17}, 90, 80});
    CHECK(up->latest.action == walk.latest.action);
    CHECK(up->writer == walk.writer);
    CHECK_FALSE(StandUp(&walk, PlayerId{1}, standing));
    CHECK_FALSE(StandUp(nullptr, PlayerId{2}, standing));
    standing.id.life = LifeId{3};
    CHECK_FALSE(StandUp(&walk, PlayerId{2}, standing));
}
