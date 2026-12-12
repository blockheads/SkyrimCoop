#include <animation/rules/Replay.h>
#include <catch2/catch.hpp>

using namespace Coop;

TEST_CASE("A busy copy presents at most four updates and their poses per graph job", "[animation][replay-time]")
{
    std::deque<TimedInput> queue;
    for (uint64_t i = 1; i <= 5; ++i)
    {
        queue.push_back({{GraphOperation::Update}, i});
        queue.push_back({{GraphOperation::Generate}, i});
    }
    const PlaybackFrame frame{{10}, {{0}, {0}}};
    CHECK(DueInputs(queue, frame) == 8);
    queue[4].input.kind = GraphOperation::Load;
    CHECK(DueInputs(queue, frame) == 4);
    queue[2].due.reset();
    CHECK(DueInputs(queue, frame) == 2);
}

TEST_CASE("A graph point accepts only one set of each native clip kind", "[animation][clip-lifetime]")
{
    GraphPoint point;
    point.next.stream.generation = 1;
    point.project = 73;
    point.state = "pose";
    point.clips = {{3, "Attack"}, {4, "Hammer"}, {47, "Move"}};
    CHECK(AcceptPoint(nullptr, point));
    point.clips.push_back({47, "MoveAgain"});
    CHECK_FALSE(AcceptPoint(nullptr, point));
    point.clips.back().slot = 7;
    CHECK_FALSE(AcceptPoint(nullptr, point));
    point.clips = {{47, std::string("Idle\0Move", 9)}};
    CHECK_FALSE(AcceptPoint(nullptr, point));
}
