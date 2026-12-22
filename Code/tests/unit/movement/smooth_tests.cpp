#include <catch2/catch.hpp>
#include <copy/rules/Representation.h>
#include <core/rules/Playback.h>
#include <movement/rules/Motion.h>
#include <movement/rules/Path.h>

using namespace Coop;

TEST_CASE("Movement follows the engine step across a late callback and keeps fractional frame time",
          "[copy-clock][strafe][req:general/close-enough:R2]")
{
    auto frame = PaceMovement({}, 1000, .017f);
    REQUIRE(frame.tick == 1000);
    for (uint64_t i = 1; i <= 60; ++i)
    {
        const auto wall = 1000 + 17 * i + (i % 2 ? 10 : 0);
        const auto next = PaceMovement(frame, wall, .017f);
        CHECK(next.tick >= frame.tick + 15);
        CHECK(next.tick <= frame.tick + 19);
        frame = next;
    }
    CHECK(PaceMovement(frame, frame.now, .017f).tick == frame.tick);
    CHECK(PaceMovement(frame, frame.now - 1, .017f).tick == frame.tick);
    CHECK(PaceMovement(frame, 5000, .017f).tick == 5000);
    CHECK(PaceMovement(frame, frame.now + 120, .017f).tick == frame.now + 120);
    CHECK(PaceMovement(frame, 2100, 0).tick == 2100);
    CHECK(PaceMovement(frame, 2100, -1).tick == 2100);

    // A long engine step after a stall can put the recording ahead of wall time.
    const auto ahead = PaceMovement({1000, 1000}, 1016, .046f);
    CHECK(ahead.tick > 1016);
    CHECK(PaceMovement(ahead, 1032, 0).tick == ahead.tick);
    CHECK(PaceMovement(ahead, 1032, .15f).tick == ahead.tick);

    frame = PaceMovement({}, 1000, 0);
    for (uint64_t i = 1; i <= 14400; ++i)
        frame = PaceMovement(frame, 1000 + 1000 * i / 144, 1.f / 144);
    CHECK(frame.tick >= 100999);
    CHECK(frame.tick <= 101001);
}

TEST_CASE("A small gap matters when the walking path is advancing past the copy",
          "[copy-clock][slow-walk][req:general/close-enough:R2]")
{
    const Location origin{SubjectId{1}, 0, 0, 5};
    const auto stopped = NextStride({}, origin, origin, 1000);
    REQUIRE(stopped.still);
    auto step = origin;
    step.x = .15f;
    step.y = .20f;
    const auto walking = NextStride(stopped, origin, step, 1020);
    CHECK_FALSE(walking.still);
    CHECK(walking.goal == step);
    CHECK(CopyTranslation(step.x, step.y, 0, 0, walking.shortStep) == LocalStep{step.x, step.y, 0});

    auto shortOfGoal = step;
    shortOfGoal.y -= .04f;
    CHECK(NextStride(walking, shortOfGoal, step, 1040).still);
    auto ahead = step;
    ahead.y += .04f;
    CHECK(NextStride(stopped, ahead, step, 1020).still);
    auto turn = origin;
    turn.yaw = 1.f;
    turn.z += .2f;
    CHECK(NextStride(stopped, origin, turn, 1020).still);
    auto other = stopped;
    other.goal.cell = SubjectId{2};
    CHECK(NextStride(other, origin, step, 1020).still);
}

TEST_CASE("Only the missing part of the first ground step is recovered over the next strides",
          "[copy-clock][strafe][req:general/close-enough:R2]")
{
    const Location origin{SubjectId{1}, 0, 0, 5};
    const auto stopped = NextStride({}, origin, origin, 1000);
    Location first = origin;
    first.x = 8.f;
    const auto started = NextStride(stopped, origin, first, 1020);
    REQUIRE(started.goal == first);
    auto half = first;
    half.x = 4.f;
    half.z = 3.f;
    auto next = first;
    next.x = 16.f;
    next.yaw = 1.f;
    auto stride = NextStride(started, half, next, 1040);
    CHECK(stride.goal.x == Approx(12.8f));
    CHECK(stride.goal.z == next.z);
    CHECK(stride.goal.yaw == next.yaw);
    for (uint64_t tick = 1060; tick <= 1120; tick += 20)
    {
        next.x += 8;
        const auto shown = stride.goal;
        stride = NextStride(stride, shown, next, tick);
        CHECK(stride.goal.x - shown.x == Approx(8.8f));
    }
    CHECK(stride.goal == next);

    next.x = 16.f;
    CHECK(NextStride(started, first, next, 1040).goal == next);
    CHECK(NextStride(started, half, next, 1200).goal == next);
    CHECK(NextStride(started, half, origin, 1040).goal == origin);
    auto pushed = half;
    pushed.x = -30.f;
    CHECK(NextStride(started, pushed, next, 1040).goal == next);
    auto door = next;
    door.cell = SubjectId{2};
    CHECK(NextStride(started, half, door, 1040).goal == door);
}

TEST_CASE("A fast display pays back fractional clock steps after jitter and stays current for an hour",
          "[copy-clock][req:general/close-enough:R4]")
{
    auto time = AdvanceClock({}, 1000, {});
    const Arrival late{1000, 650};
    for (uint64_t now = 1007; now < 4000; now += 7)
        time = AdvanceClock(time, now, {&late, 1});
    CHECK(time.now - time.tick == 400);
    const auto end = time.now + 3600000;
    bool smooth = true;
    while (time.now < end)
    {
        const auto next = AdvanceClock(time, time.now + 7, {});
        smooth &= next.tick >= time.tick + 7 && next.tick <= time.tick + 8;
        time = next;
    }
    CHECK(smooth);
    CHECK(time.now - time.tick == 60);
    CHECK(AdvanceClock(time, time.now - 1, {}).tick == time.tick);
}

TEST_CASE("Both ends must be grounded for a controller step and a turn takes the short arc",
          "[copy-step][req:general/close-enough:R2]")
{
    const ActorSample first{{}, {}, 100, {SubjectId{1}, 0, 0, 0, 6.2f}};
    const ActorSample next{{}, {}, 200, {SubjectId{1}, 0, 0, 40, .1f, 0, false}};
    const auto half = Interpolate(first, next, 150);
    CHECK_FALSE(half.grounded);
    CHECK(half.yaw > 6.2f);
    CHECK(half.z == 20);
    CHECK(Interpolate(first, next, 200) == next.place);
}

TEST_CASE("Corrections expire on playback time and never sweep a doorway or a fall",
          "[copy-clock][copy-correction][req:general/close-enough:R4]")
{
    const Location shown{SubjectId{1}, 10, 4, 2};
    Location path{shown.cell, 25, 0, 0};
    const auto offset = CorrectPath(shown, path, 700);
    CHECK(FollowPath(path, offset, 700) == shown);
    CHECK(FollowPath(path, offset, 750).x == Approx(17.5f));
    CHECK(FollowPath(path, offset, 800) == path);
    auto street = path;
    street.x = 400;
    CHECK(CorrectPath(shown, street, 700).duration == 0);
    path.lying = true;
    CHECK(CorrectPath(shown, path, 700).duration == 0);
    path.lying = false;
    path.cell = SubjectId{2};
    CHECK(CorrectPath(shown, path, 700).duration == 0);
}

TEST_CASE("Coarse movement is safe only for an ordinary walker far from every player",
          "[copies][req:general/close-enough:R5]")
{
    ActorRecord npc{};
    const Location walking{SubjectId{1}, 10000, 10};
    const Location players[]{{walking.cell, 7900}, {SubjectId{2}, 10200}};
    CHECK(SampleInterval(&npc, walking, players, false) == 16);
    CHECK(SampleInterval(&npc, walking, {players, 1}, false) > 16);
    CHECK(SampleInterval(&npc, walking, {}, false) == 16);
    CHECK(SampleInterval(&npc, walking, {players, 1}, true) == 16);
    npc.actor.state.drawn = true;
    CHECK(SampleInterval(&npc, walking, {players, 1}, false) == 16);
    npc.actor.state.drawn = false;
    npc.player = true;
    CHECK(SampleInterval(&npc, walking, {players, 1}, false) == 16);
}

TEST_CASE("A pose from the previous registration cannot release a newly placed model",
          "[copies][req:general/arriving-later:R6]")
{
    const ActorLife body{SubjectId{7}, LifeId{1}};
    const ActorKey key{WorldId{2}, body, 13, 14, 15, 16};
    GraphTime pose{key, 99};
    const auto through = [&] -> std::optional<uint64_t> {
        const auto* played = PlayedBy(key, {&pose, 1});
        return played ? std::optional(played->tick) : std::nullopt;
    };
    CHECK_FALSE(ReadyToShow(key, false, {}, {}));
    CHECK(ReadyToShow(key, true, {}, {}));
    CHECK_FALSE(ReadyToShow(key, true, 100, through()));
    pose.tick = 101;
    CHECK(ReadyToShow(key, true, 100, through()));
    --pose.actor.model;
    CHECK_FALSE(PlayedBy(key, {&pose, 1}));
    CHECK_FALSE(ReadyToShow(key, true, 100, through()));

    ActorCondition target;
    target.sneaking = true;
    auto seen = target;
    seen.health.current = 99;
    CHECK(DressedForDisplay(BuildStep::State, seen, target));
    CHECK_FALSE(DressedForDisplay(BuildStep::Hands, seen, target));
    seen.sneaking = false;
    CHECK_FALSE(DressedForDisplay(BuildStep::State, seen, target));
}

TEST_CASE("A copy is shown once it has played what was due when its first pose job ran",
          "[copies][req:general/arriving-later:R6]")
{
    // Received through 500, due through 100 at its first job.
    CHECK(ShowFrom(500, 100, true) == 100);
    CHECK(ShowFrom(500, 100, false) == 500);
    CHECK(ShowFrom(90, 100, true) == 90);
}

TEST_CASE("An engine-created exterior cell is addressed by worldspace and signed grid", "[copies][movement]")
{
    const auto key = GeneratedCell(60, -5, 20);
    CHECK(key > SubjectId{UINT32_MAX});
    CHECK(key != GeneratedCell(61, -5, 20));
    CHECK(key != GeneratedCell(60, -5, -20));
    CHECK(key != GeneratedCell(60, 5, 20));
    CHECK(GeneratedCell(0xff001234, 5, 20) == SubjectId{});
    CHECK(GeneratedCell(60, 65535, 0) == SubjectId{});
}

TEST_CASE("One late arrival changes the shared delay immediately and expires after its own window",
          "[copy-clock][req:general/close-enough:R4]")
{
    const auto before = AdvanceClock({}, 9984, {});
    const Arrival heard[]{{10000, 9780}, {10000, 9980}, {10000, 10001}};
    const auto spike = AdvanceClock(before, 10000, heard);
    CHECK(spike.delay == 220 + 60);
    CHECK(spike.tick > before.tick);
    CHECK(spike.tick < before.tick + 16);
    CHECK(AdvanceClock(spike, 10000, heard).tick == spike.tick);

    // After a stall, jump to the delayed tick. Only the old spike ages out on the next frame.
    const Arrival window[]{{10000, 9780}, {12990, 12970}};
    const auto resumed = AdvanceClock(spike, 13000, window);
    CHECK(resumed.tick == 13000 - 280);
    const auto next = AdvanceClock(resumed, 13001, window);
    CHECK(next.delay == 20 + 60);
    CHECK(next.tick == resumed.tick + 1);
}
