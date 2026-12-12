#include <animation/rules/Replay.h>
#include <catch2/catch.hpp>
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
