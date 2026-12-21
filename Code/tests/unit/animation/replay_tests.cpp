#include <animation/rules/Replay.h>
#include <animation/rules/Variables.h>
#include <catch2/catch.hpp>
#include <fake/ActorModels.h>

using namespace Coop;

TEST_CASE("A copy lists an active ragdoll once even between graph updates", "[animation][ragdoll-passes]")
{
    CHECK(NeedsRagdollPass(false, true, false));
    CHECK_FALSE(NeedsRagdollPass(true, true, false));
    CHECK_FALSE(NeedsRagdollPass(false, false, false));
    CHECK_FALSE(NeedsRagdollPass(false, true, true));
}

TEST_CASE("Graph zero follows the player's body through a camera switch and detects a real replacement",
          "[animation][camera]")
{
    Tests::ActorModels player;
    const auto* model = Engine::GraphModel(player);
    CHECK(model == &player.body);
    player.firstPerson = false;
    CHECK(Engine::GraphModel(player) == model);
    Tests::ActorModels replacement;
    CHECK(Engine::GraphModel(replacement) != model);
    Tests::ActorModels npc{99};
    CHECK(Engine::GraphModel(npc) == npc.GetNiNode());
}

TEST_CASE("An idle drops obsolete props and replaces a shown prop that should be hidden", "[animation][props]")
{
    const std::vector<GraphProp> held{{7, true}, {8, true}, {9, true}};
    CHECK(StaleProps(held, {{8, false}, {9, true}}) == std::vector<uint32_t>{7, 8});
    CHECK(StaleProps(held, held).empty());
}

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
    CHECK_FALSE(LevelWithPlayback(queue, frame));
    CHECK(LevelWithPlayback(queue, {{4}, {{0}, {0}}}));
    CHECK(LevelWithPlayback({}, frame));
    for (auto& entry : queue)
        entry.input.tick = *entry.due;
    CHECK(DueThrough(queue, {{3}, {{0}, {0}}}, 0) == 3);
    CHECK(DueThrough({}, frame, 7) == 7);
    queue[4].input.kind = GraphOperation::Load;
    CHECK(DueInputs(queue, frame) == 4);
    CHECK_FALSE(LevelWithPlayback(queue, {{4}, {{0}, {0}}})); // Files to read first.
    queue[2].due.reset();
    CHECK(DueInputs(queue, frame) == 2);
}

TEST_CASE("Only the writer for the current actor life owns the graph", "[animation][copies]")
{
    constexpr ActorLife body{SubjectId{21}, LifeId{7}};
    constexpr PlayerId writer{3};
    const ActorRole role{body, writer};
    CHECK(OwnsGraph(role, writer, body));
    CHECK_FALSE(OwnsGraph({}, writer, body));
    CHECK_FALSE(OwnsGraph(role, PlayerId{2}, body));
    CHECK_FALSE(OwnsGraph(role, writer, {body.actor, LifeId{8}}));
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

TEST_CASE("Only an action's clips stay with the process: its interaction's end would release an instant set",
          "[animation][clip-lifetime][walk-to-furniture]")
{
    CHECK(HolderOf({3, "attackStart"}) == ClipHolder::Process);
    CHECK(HolderOf({4, "IdleChairFrontEnter"}) == ClipHolder::Copy);
    CHECK(HolderOf({47, "NPC_TurnToWalkRight90"}) == ClipHolder::Copy);
}

TEST_CASE("An interrupted graph asks again after a missing answer, once per retry interval",
          "[animation][replay-start]")
{
    CHECK(RetryPoint(0, 0) == 2000);
    CHECK_FALSE(RetryPoint(1999, 2000));
    CHECK(RetryPoint(2000, 2000) == 4000);
}

TEST_CASE("Word edits are ordered, bounded and relative to a complete baseline", "[animation][replay-time]")
{
    const std::vector<uint32_t> last{0, 1, 3, 4};
    const std::vector<uint32_t> current{0, 1, 0x7fc00023, 4};
    const auto delta = ChangedWords(last, current);
    REQUIRE(delta);
    CHECK(*delta == std::vector<WordChange>{{2, 0x7fc00023}});
    CHECK(ApplyChanges(last, *delta) == current);
    CHECK_FALSE(ApplyChanges({}, *delta));
    CHECK_FALSE(ApplyChanges(last, std::vector<WordChange>{{4, 0}}));
    CHECK_FALSE(ChangedWords({}, current));
    CHECK_FALSE(ChangedWords(last, std::vector<uint32_t>{1, 2, 3, 4}));
    GraphInput sample;
    sample.incremental = true;
    sample.changes = {{2, 1}, {2, 2}};
    CHECK_FALSE(ValidChanges(sample));
    sample.changes = {{3, 1}, {1, 2}};
    CHECK_FALSE(ValidChanges(sample));
    sample.changes = *delta;
    CHECK(ValidChanges(sample));
    sample.variables.words = last;
    CHECK_FALSE(ValidChanges(sample));
    sample.incremental = false;
    CHECK_FALSE(ValidChanges(sample));
}

TEST_CASE("A closed recording cannot restart until the next generation", "[animation][lifetime]")
{
    const GraphStreamId id{{SubjectId{18}, LifeId{3}}, 7};
    StreamPosition last{{id, 27, 14}, 900};
    CHECK(CanEndGraph(last, id));
    CHECK_FALSE(CanEndGraph(last, {id.body, 6}));
    last.state = GraphPhase::Ended;
    CHECK_FALSE(CanEndGraph(last, id));
    GraphPoint point{last.next, 901, 73, "walk"};
    CHECK_FALSE(AcceptPoint(&last, point));
    CHECK(DecideRun(&last, {last.next, {{GraphOperation::Update, 903, 0.02f}}}).step == Feed::Reject);
    ++point.next.stream.generation;
    CHECK(AcceptPoint(&last, point));
}

TEST_CASE("A graph step starts only the missing half of a knock or get-up", "[animation][knock]")
{
    for (uint8_t state = 0; state < 8; ++state)
    {
        CHECK(NeedsBodyChange(GraphEvent::Ragdoll, state) == (state == 0));
        CHECK(NeedsBodyChange(GraphEvent::GetUpBegin, state) == (state >= 1 && state <= 4));
        CHECK_FALSE(NeedsBodyChange(GraphEvent::Sent, state));
    }
    CHECK(NodeChoice({{5, 1}, {9, 0}}, 9, 1) == 0);
    CHECK(NodeChoice({{5, 1}}, 9, -1) == -1);
}

TEST_CASE("An update at the operation limit still gets its own generate pass", "[animation][graph-stream]")
{
    std::deque<TimedInput> queue(63, TimedInput{{GraphOperation::Event}, 10});
    const PlaybackFrame frame{{10}, {{0}, {0}}};
    queue.push_back({{GraphOperation::Update}, 10});
    queue.push_back({{GraphOperation::Generate}, 10});
    queue.push_back({{GraphOperation::Generate}, 10});
    CHECK(DueInputs(queue, frame) == 65);
    queue[63].input.kind = GraphOperation::Event;
    CHECK(DueInputs(queue, frame) == 64);
    queue[63].input.kind = GraphOperation::Update;
    queue[64].due = 11;
    CHECK(DueInputs(queue, frame) == 64);
}

TEST_CASE("Only a hidden arrival backlog beyond one second and one job asks for a fresh point",
          "[animation][arrival-pose][req:general/arriving-later:R6]")
{
    std::deque<TimedInput> queue;
    CHECK_FALSE(NeedsArrivalPoint(queue, 5000));
    queue.push_back({{GraphOperation::Event}});
    CHECK_FALSE(NeedsArrivalPoint(queue, 5000));

    // Five updates spanning less than one second stay within the reveal window.
    queue.clear();
    for (uint64_t i = 0; i < 5; ++i)
        queue.push_back({{GraphOperation::Update, 1000 + i * 200}, 1000 + i * 200});
    CHECK_FALSE(NeedsArrivalPoint(queue, 1999));

    // Four updates spanning over one second still fit in a single graph job (kUpdatesPerJob = 4).
    queue.clear();
    for (uint64_t i = 0; i < 4; ++i)
        queue.push_back({{GraphOperation::Update, 1000 + i * 400}, 1000 + i * 400});
    queue.push_back({{GraphOperation::Event}, 2200});
    queue.push_back({{GraphOperation::Generate}, 2200});
    CHECK_FALSE(NeedsArrivalPoint(queue, 2200));

    // Five updates spanning at least 1000 ms require a fresh sync point.
    queue.push_back({{GraphOperation::Update, 2250}, 2250});
    CHECK(NeedsArrivalPoint(queue, 2250));
    CHECK_FALSE(NeedsArrivalPoint(queue, 1999));
}

TEST_CASE("A visible copy replaces only a waiting point behind a second of plain steps in the same idle",
          "[animation][arrival-pose][stale-idle][req:features/animation:R3]")
{
    GraphPoint waiting;
    waiting.tick = 1000;
    waiting.project = 73;
    waiting.variables.sit = 3;
    waiting.clips = {{47, "Sit"}};
    std::deque<TimedInput> queue;
    for (uint64_t i = 1; i <= 50; ++i)
    {
        GraphInput step{GraphOperation::Update, 1000 + i * 25};
        step.variables.sit = 3;
        queue.push_back({step, step.tick});
        queue.push_back({{GraphOperation::Generate}, step.tick});
    }
    auto fresh = waiting;
    fresh.tick = 2250;
    CHECK(QuietBacklog(waiting, queue, 2250, false));
    CHECK(ReplacesWaitingIdle(waiting, queue, 2250, fresh, false));

    // A pair keeps its own order.
    CHECK_FALSE(QuietBacklog(waiting, queue, 2250, true));
    CHECK_FALSE(ReplacesWaitingIdle(waiting, queue, 2250, fresh, true));

    // Under a second the steps play in order, also when an answer comes.
    const std::deque<TimedInput> shortQueue(queue.begin(), queue.begin() + 60);
    CHECK_FALSE(QuietBacklog(waiting, shortQueue, 1750, false));
    CHECK_FALSE(ReplacesWaitingIdle(waiting, shortQueue, 1750, fresh, false));

    // An event (a ragdoll or get-up among them) or a clip load anywhere in the queue keeps it.
    for (const auto kind : {GraphOperation::Event, GraphOperation::Load})
    {
        auto withEvent = queue;
        withEvent[41].input.kind = kind;
        CHECK_FALSE(QuietBacklog(waiting, withEvent, 2250, false));
        CHECK_FALSE(ReplacesWaitingIdle(waiting, withEvent, 2250, fresh, false));
    }

    // A step that changes the sit state is a change of idle.
    auto stood = queue;
    stood[80].input.variables.sit = 4;
    CHECK_FALSE(QuietBacklog(waiting, stood, 2250, false));
    CHECK_FALSE(ReplacesWaitingIdle(waiting, stood, 2250, fresh, false));

    // The answer must be the same idle and newer.
    auto other = fresh;
    other.clips = {{3, "ChairExit"}};
    CHECK_FALSE(ReplacesWaitingIdle(waiting, queue, 2250, other, false));
    other = fresh;
    other.variables.sit = 4;
    CHECK_FALSE(ReplacesWaitingIdle(waiting, queue, 2250, other, false));
    other = fresh;
    other.project = 74;
    CHECK_FALSE(ReplacesWaitingIdle(waiting, queue, 2250, other, false));
    CHECK_FALSE(ReplacesWaitingIdle(waiting, queue, 2250, waiting, false));
}

TEST_CASE("A sync point ahead of playback is prepared and restored only once due", "[replay][arrival-pose]")
{
    const ActorKey key{WorldId{2}, {SubjectId{7}, LifeId{1}}, 13, 14, 15, 16};
    NativeGraph graph;
    graph.key = key;
    graph.project = 73;
    GraphPoint point;
    point.project = 73;
    point.tick = 100;
    const auto at = [](uint64_t aTick) { return PlaybackFrame{{aTick}, {{0}, {0}}}; };
    CHECK(DecideReplay(key, graph, {}, &point, nullptr, at(99)) == ReplayStep::Prepare);
    CHECK(DecideReplay(key, graph, {}, &point, nullptr, at(5000)) == ReplayStep::Restore);
    point.project = 74;
    CHECK(DecideReplay(key, graph, {}, &point, nullptr, at(99)) == ReplayStep::Wait);
}

TEST_CASE("Only a passing action's files wait for a fresh point", "[replay][arrival-pose]")
{
    GraphPoint point;
    CHECK_FALSE(AwaitsFreshPoint(true, false, point));
    point.clips = {{4, "Lean"}};
    CHECK_FALSE(AwaitsFreshPoint(true, false, point));
    point.clips = {{4, "Lean"}, {3, "TurnLeft"}};
    CHECK(AwaitsFreshPoint(true, false, point));
    // A read already under way is used. A copy that is shown or keeps up never waits.
    CHECK_FALSE(AwaitsFreshPoint(true, true, point));
    CHECK_FALSE(AwaitsFreshPoint(false, false, point));
}
