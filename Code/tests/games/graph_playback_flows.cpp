#include <fake/PlaybackGames.h>
using namespace Coop;
using namespace Coop::Tests;

namespace
{
void RecordStep(GraphRecorder& aRecorder, uint64_t aTick, float aStep, GraphVariables aVariables,
                std::optional<GraphPoint> aPoint, std::vector<NodePick> aPicks = {})
{
    aRecorder.BeginUpdate(aTick, aStep, std::move(aVariables), std::move(aPoint));
    aRecorder.EndUpdate(std::move(aPicks));
}
} // namespace

TEST_CASE_METHOD(PlaybackGames, "NPC actions wait for the same playback time as their movement",
                 "[animation][replay-time][copy-clock][req:features/animation:R3][req:features/animation:R4]")
{
    auto sample = Start();
    const auto point = Loop();
    Point(point);
    REQUIRE(away.restores.size() == 1);
    home.Emit(source, {point.next, {Event(66), Event(67)}});
    Frames(3);
    CHECK(away.events.empty());
    sample.tick = 1100;
    sample.place.x = 200;
    host.Movement().Sample(world, sample);
    auto cursor = point.next;
    cursor.operation += 2;
    home.Emit(source, {cursor, {StepAt(1000), {GraphOperation::Generate}}});
    Frames(2);
    CHECK(away.events.empty());
    CHECK(away.positions.at(guard.actor).x == Approx(40));
    now = 1060;
    Frame();
    CHECK(guest.Movement().Playback() == 1000);
    CHECK(away.positions.at(guard.actor).x == Approx(100));
    REQUIRE(away.events.size() == 2);
    CHECK(away.events.front().first == 66);
    CHECK(away.events.back().first == 67);
    CHECK(away.events.front().second == Event(66).variables);
    CHECK(away.graphs.at(guard.actor).variables == StepAt(1000).variables);
    CHECK(away.operations ==
          std::vector{GraphOperation::Event, GraphOperation::Event, GraphOperation::Update, GraphOperation::Generate});
    CHECK(home.operations.empty());
}

TEST_CASE_METHOD(PlaybackGames, "A gap invalidates queued events and resumes at the owner's next sync point",
                 "[animation][replay-start][req:features/animation:R3]")
{
    auto point = Loop();
    Point(point);
    home.Emit(source, {point.next, {Event(5)}});
    Frames(2);
    const GraphCursor later{point.next.stream, 13, 6};
    home.Emit(source, {later, {StepAt(930)}});
    Frames(3);
    CHECK(away.events.empty());
    CHECK(away.steps.empty());
    CHECK(away.restores.size() == 1);
    point.next.operation = 14;
    point.next.update = 7;
    point.tick = 930;
    point.state = "ForgeLoop@0.8";
    home.captured = point;
    home.Emit(source, point);
    Frames(3);
    REQUIRE(away.restores.size() == 2);
    CHECK(away.restores.back() == point);
    home.Emit(source, {point.next, {Event(7), StepAt(940)}});
    Frames(3);
    REQUIRE(away.events.size() == 1);
    CHECK(away.events.front().first == 7);
    CHECK(away.steps == std::vector{0.025f});
}

TEST_CASE_METHOD(PlaybackGames, "A copy whose graph is replaced starts again from a new sync point",
                 "[animation][replay-start][lifetime][req:features/animation:R3]")
{
    auto point = Loop();
    Point(point);
    const auto old = awayActors.actors.at(guard.actor).key;
    away.beforeWrite = [&] { awayActors.Rebuild(guard.actor); };
    home.Emit(source, {point.next, {Event(30), StepAt(935)}});
    point.next.operation += 2;
    ++point.next.update;
    point.tick = 935;
    point.state = "Turn@0.3";
    home.captured = point;
    Frames(3);
    CHECK(away.events.empty());
    CHECK(away.steps.empty());
    guest.Actors().Changed(old);
    away.project = 96;
    Frames(9);
    CHECK(away.restores.size() == 1);
    away.project = point.project;
    Frames(3);
    REQUIRE(away.restores.size() == 2);
    CHECK(away.restores.back() == point);
    CHECK(away.events.empty());
}

TEST_CASE_METHOD(PlaybackGames, "An owner whose graph is replaced gives its copy a new sync point",
                 "[animation][replay-start][lifetime][req:features/animation:R3]")
{
    Point(Loop());
    home.Emit(source, {Loop().next, {Event(8), StepAt(932)}});
    auto& fresh = home.local.at(guard.actor);
    ++fresh.graph;
    auto replacement = Loop(2);
    replacement.state = "Idle";
    home.Emit(fresh, replacement);
    Frames(3);
    CHECK(away.events.empty());
    REQUIRE(away.restores.size() == 2);
    CHECK(away.restores.back() == replacement);
    home.Emit(source, Loop(3));
    Frames(3);
    CHECK(away.restores.size() == 2);
}

TEST_CASE_METHOD(PlaybackGames, "A copy arriving mid-loop is in its owner's loop from its sync point",
                 "[animation][replay-points][req:general/arriving-later:R2][req:general/arriving-later:R3]")
{
    const auto sample = Start();
    auto point = Loop();
    Point(point);
    home.Emit(source, {point.next, {Event(81), StepAt(930)}});
    Frames(3);
    point.next.operation += 2;
    ++point.next.update;
    point.tick = 930;
    point.state = "ForgeLoop@0.6";
    home.captured = point;
    REQUIRE(away.events.size() == 1);
    FakeCopies actors;
    FakeInventory bag;
    FakePlayback observed(actors);
    Game arriving(world, cy, ana, third,
                  {.inventory = bag, .copies = &actors, .movement = &observed, .animation = &observed});
    REQUIRE(host.Join(cy, {third}));
    for (int frame = 0; frame < 12; ++frame)
    {
        host.UpdateAt(now);
        for (auto& packet : host.Outgoing())
        {
            REQUIRE(packet.reliable);
            if (packet.destination == cy)
                arriving.Bind(ana).Receive(std::move(packet.bytes));
            else
                guest.Bind(ana).Receive(std::move(packet.bytes));
        }
        guest.UpdateAt(now);
        arriving.UpdateAt(now);
        arriving.BetweenFrames();
    }
    REQUIRE(observed.restores.size() == 1);
    CHECK(observed.restores.front() == point);
    CHECK(observed.positions.at(guard.actor) == sample.place);
    CHECK(observed.events.empty());
    CHECK(away.restores.size() == 1);
    CHECK(away.events.size() == 1);
}

TEST_CASE_METHOD(PlaybackGames, "Movement and graph events share the same clock with different game uptimes",
                 "[animation][copy-clock][req:features/animation:R4]")
{
    const uint64_t start = 121000;
    host.Movement().Change({MotionChange::Start, {guard, {}, start, {hall, 10}}});
    const auto point = Loop(1, start);
    Point(point);
    auto sample = host.Movement().Current(guard.actor)->latest;
    sample.tick += 200;
    sample.place.x = 50;
    host.Movement().Sample(world, sample);
    home.Emit(source, {point.next, {Event(43), StepAt(start + 100)}});
    Frames(3);
    now = 1159;
    Frame();
    CHECK(away.events.empty());
    now = 1160;
    Frame();
    CHECK(away.positions.at(guard.actor).x == Approx(30));
    CHECK(away.restores == std::vector{point});
    CHECK(away.events.size() == 1);
    REQUIRE(guest.Graphs().Played().size() == 1);
    CHECK(guest.Graphs().Played().front().tick == start + 100);
}

TEST_CASE_METHOD(PlaybackGames, "A graph refresh survives a temporarily unavailable capture",
                 "[animation][replay-start][req:features/animation:R3]")
{
    auto point = Loop();
    Point(point);
    REQUIRE(away.restores.size() == 1);
    home.Emit(source, {point.next, {Event(8), StepAt(920)}});
    Frames(3);
    const auto old = awayActors.actors.at(guard.actor).key;
    awayActors.Rebuild(guard.actor);
    guest.Actors().Changed(old);
    home.captured.reset();
    Frames(10);
    home.captured = point;
    Frames(5);
    CHECK(away.restores.size() == 1);
    point.next.operation += 2;
    ++point.next.update;
    point.tick = 920;
    home.captured = point;
    Frames(12);
    REQUIRE(away.restores.size() == 2);
    CHECK(away.restores.back() == point);
    CHECK(away.events.size() == 1);
}

TEST_CASE_METHOD(PlaybackGames, "A generated pose between an event and its update does not strand the event",
                 "[animation][replay-time][req:features/animation:R3]")
{
    const auto point = Loop();
    Point(point);
    home.Emit(source, {point.next, {Event(12), {GraphOperation::Generate}}});
    Frames(2);
    CHECK(away.operations.empty());
    auto next = point.next;
    next.operation += 2;
    home.Emit(source, {next, {StepAt(920)}});
    Frames(3);
    CHECK(away.operations == std::vector{GraphOperation::Event, GraphOperation::Generate, GraphOperation::Update});
}

TEST_CASE_METHOD(PlaybackGames, "The clock follows a graph job only once the matching copy executes it",
                 "[animation][lifetime][req:features/animation:R3]")
{
    away.deferGraph = true;
    Point(Loop());
    auto job = away.scheduled.lock();
    REQUIRE(job);
    Frames(2);
    CHECK(guest.Graphs().Played().empty());
    const auto& key = awayActors.actors.at(guard.actor).key;
    REQUIRE(job->Execute(key, away) == GraphResult::Applied);
    CHECK(job->Execute(key, away) == GraphResult::Applied);
    Frame();
    REQUIRE(guest.Graphs().Played().size() == 1);
    CHECK(guest.Graphs().Played().front().tick == Loop().tick);
    CHECK(away.restores.size() == 1);

    home.Emit(source, {Loop().next, {StepAt(921)}});
    Frames(2);
    job = away.scheduled.lock();
    REQUIRE(job);
    awayActors.Rebuild(guard.actor);
    CHECK(job->Execute(awayActors.actors.at(guard.actor).key, away) == GraphResult::Failed);
    CHECK(away.steps.empty());
    Frames(2);
    CHECK(guest.Graphs().Played().empty());
}

TEST_CASE_METHOD(PlaybackGames, "A player first seen mid-blend publishes a point before its first real step",
                 "[animation][replay-start][req:features/animation:R2][req:features/animation:R3]")
{
    host.Actors().Report(Dressed(first));
    Frames(8);
    const auto player = home.local.at(first.actor);
    home.recorder = std::make_unique<GraphRecorder>(player);
    auto& graph = *home.recorder;
    graph.Event(45, {});
    RecordStep(graph, 870, 0.012f, {}, GraphPoint{});
    graph.Generate();
    Frames(3);
    CHECK(graph.WantsPoint());
    CHECK(away.restores.empty());
    const auto vars = Event(9).variables;
    RecordStep(graph, 900, 0.015f, vars, Loop());
    graph.Generate();
    graph.Event(10, {});
    RecordStep(graph, 920, 0.02f, {}, {});
    graph.Generate();
    Frames(4);
    CHECK_FALSE(graph.WantsPoint());
    REQUIRE(away.restores.size() == 1);
    const auto& seen = away.restores.front();
    CHECK(seen.next == GraphCursor{{first, player.graph}});
    CHECK(seen.variables == vars);
    CHECK(away.steps == std::vector{0.015f, 0.02f});
    CHECK(away.operations == std::vector{GraphOperation::Update, GraphOperation::Generate, GraphOperation::Event,
                                         GraphOperation::Update, GraphOperation::Generate});
}

TEST_CASE_METHOD(PlaybackGames, "A refreshed graph and its first update cannot arrive in reverse order",
                 "[animation][replay-start][req:features/animation:R3]")
{
    home.recorder = std::make_unique<GraphRecorder>(source);
    auto& graph = *home.recorder;
    RecordStep(graph, 900, 0.012f, {}, Loop());
    graph.Generate();
    Frames(3);
    REQUIRE(away.restores.size() == 1);
    const auto old = awayActors.actors.at(guard.actor).key;
    awayActors.Rebuild(guard.actor);
    guest.Actors().Changed(old);
    Frames(12);
    REQUIRE(graph.WantsPoint());
    RecordStep(graph, 921, 0.016f, {}, {});
    graph.Generate();
    RecordStep(graph, 930, 0.009f, {}, Loop());
    graph.Generate();
    Frames(4);
    REQUIRE(away.restores.size() == 2);
    CHECK(away.restores.back().next == GraphCursor{{guard, source.graph}, 4, 2});
    CHECK(away.steps == std::vector{0.012f, 0.009f});
}

TEST_CASE("A stalled game bounds recorded inputs and reanchors after resuming",
          "[animation][req:features/animation:R3]")
{
    GraphRecorder graph(source);
    RecordStep(graph, 900, 0.01f, {}, Loop());
    for (unsigned i = 0; i < 5000; ++i)
        RecordStep(graph, 920 + i, 0.01f, {}, {});
    CHECK(graph.WantsPoint());
    CHECK(graph.Drain().empty());
    RecordStep(graph, 6200, 0.01f, {}, Loop());
    const auto fresh = graph.Drain();
    REQUIRE(fresh.size() == 2);
    const auto& point = std::get<GraphPoint>(fresh[0].data);
    CHECK(point.next.operation > 0);
    CHECK(std::get<GraphRun>(fresh[1].data).first == point.next);
}

TEST_CASE_METHOD(PlaybackGames, "Sparse graph inputs survive a transport boundary and a changed local graph value",
                 "[animation][graph-delta][req:features/animation:R3][req:features/animation:R4]")
{
    home.recorder = std::make_unique<GraphRecorder>(source);
    auto& capture = *home.recorder;
    GraphVariables words{std::vector<uint32_t>(1024, 0x3f800000), 37, 19};
    auto anchor = Loop();
    words.sit = 3;
    anchor.props = {{82, true}, {83, false}};
    RecordStep(capture, 900, 0.01f, words, anchor);
    capture.Generate();
    Frames(3);
    REQUIRE(away.restores.size() == 1);
    CHECK(away.restores.back().props == anchor.props);
    CHECK(away.restores.back().variables.sit == 3);
    words.sit = 0;
    away.graphs.at(guard.actor).variables.words[77] = 0;
    words.words[19] = 0x80000000;
    words.random = 81;
    capture.Event(41, words);
    const auto event = words;
    words.words.back() = 0x7fc12345;
    const std::vector<NodePick> picks{{32, 7}, {17, 1}};
    RecordStep(capture, 912, 0.012f, words, {}, picks);
    capture.Generate();
    Frames(4);
    REQUIRE(away.events.size() == 1);
    CHECK(away.events.front().second == event);
    CHECK(away.graphs.at(guard.actor).variables == words);
    CHECK(away.picks == picks);
    CHECK(away.graphs.at(guard.actor).variables.sit == 0);
}

TEST_CASE("A fresh point restarts variable deltas even across an exact 1024 input boundary",
          "[animation][graph-delta][req:features/animation:R3]")
{
    GraphRecorder capture(source);
    const GraphVariables vars{std::vector<uint32_t>(256, 12345), 4, 9};
    RecordStep(capture, 900, 0.01f, vars, Loop());
    for (unsigned i = 0; i < 1024; ++i)
        RecordStep(capture, 901 + i, 0.01f, vars, {});
    const auto batches = capture.Drain();
    REQUIRE(batches.size() == 3);
    const auto& first = std::get<GraphRun>(batches[1].data);
    const auto& second = std::get<GraphRun>(batches[2].data);
    CHECK(first.inputs.size() == 1024);
    REQUIRE(second.inputs.size() == 1);
    CHECK(second.first.operation == 1024);
    CHECK(second.first.update == 1024);
    CHECK(second.inputs[0].incremental);
    CHECK(second.inputs[0].changes.empty());
    CHECK(Wire::ToBytes(second).size() < 64);
    capture.RequestPoint();
    RecordStep(capture, 2000, 0.01f, vars, Loop());
    const auto refreshed = capture.Drain();
    REQUIRE(refreshed.size() == 2);
    const auto& resumed = std::get<GraphRun>(refreshed.back().data);
    CHECK_FALSE(resumed.inputs[0].incremental);
    CHECK(resumed.inputs[0].variables == vars);
}

TEST_CASE_METHOD(PlaybackGames, "Events from a graph step follow its inputs and completed node picks",
                 "[animation][replay-time][req:features/animation:R3]")
{
    GraphRecorder capture(source);
    capture.BeginUpdate(900, 0.012f, {}, Loop());
    capture.Event(55, {});
    CHECK(capture.Drain().empty());
    capture.EndUpdate({{7, 1}});
    const auto batches = capture.Drain();
    REQUIRE(batches.size() == 2);
    const auto& inputs = std::get<GraphRun>(batches.back().data).inputs;
    REQUIRE(inputs.size() == 2);
    CHECK(inputs.front().picks == std::vector<NodePick>{{7, 1}});
    CHECK(inputs.back().event == 55);
}

TEST_CASE_METHOD(PlaybackGames, "A graph restored after a missed unload puts the cup away and keeps the hammer",
                 "[animation][props][req:features/animation:E9]")
{
    auto drinking = Loop();
    drinking.props = {{42, true}, {43, true}};
    Point(drinking);
    REQUIRE(away.props.at(guard.actor) == drinking.props);
    auto working = Loop(2);
    working.props = {{43, true}};
    home.local.at(guard.actor).graph = 2;
    home.Emit(home.local.at(guard.actor), working);
    Frames(4);
    REQUIRE(away.restores.size() == 2);
    CHECK(away.props.at(guard.actor) == working.props);
}

TEST_CASE_METHOD(PlaybackGames, "A distant NPC keeps moving when its owner stops animating the graph",
                 "[animation][replay-start][req:features/animation:R1][req:features/animation:R4]")
{
    Start();
    const auto copy = awayActors.actors.at(guard.actor).key;
    auto point = Loop();
    Point(point);
    Frames(2);
    REQUIRE(guest.Graphs().Played().size() == 1);

    away.deferGraph = true;
    home.Emit(source, {point.next, {Event(14), StepAt(925)}});
    Frames(2);
    REQUIRE_FALSE(away.scheduled.expired());
    // The actor is still loaded. Its owner no longer has a graph to record.
    home.local.erase(guard.actor);
    Frames(4);
    CHECK(away.scheduled.expired());
    CHECK(away.resumed == std::vector{guard});
    CHECK(guest.Graphs().Played().empty());
    CHECK(guest.Movement().Current(guard.actor));
    CHECK(awayActors.actors.at(guard.actor).key == copy);

    away.deferGraph = false;
    auto returned = source;
    ++returned.graph;
    home.local[guard.actor] = returned;
    point = Loop(returned.graph, 985);
    home.Emit(returned, point);
    Frames(2);
    CHECK(away.restores.size() == 1);
    now = 1060;
    Frames(4);
    CHECK(away.events.empty());
    REQUIRE(away.restores.size() == 2);
    CHECK(away.restores.back() == point);
    CHECK(guest.Graphs().Played().size() == 1);
}

TEST_CASE_METHOD(PlaybackGames, "Copy hands settle against the owner even if a graph replacement lost the draw event",
                 "[equipment][animation][req:features/actors:E5][req:general/same-on-every-game:R4]")
{
    auto owner = Dressed(guard);
    auto& shown = awayActors.actors.at(guard.actor);
    const bool before = GENERATE(true, false);
    if (before)
        Point(Loop());
    for (const bool drawn : {false, true})
    {
        owner.state.drawn = drawn;
        host.Actors().Report(owner);
        Frames(5);
        REQUIRE(shown.state.drawn == drawn);
        // A state of 2 still reads sheathed, and 5 still reads drawn. Neither has reached its end.
        shown.weaponChanging = true;
        if (!before && !drawn)
            Point(Loop());
        Frames(5);
        CHECK_FALSE(shown.weaponChanging);
        CHECK(shown.state.drawn == drawn);
        CHECK(shown.hands == owner.hands);
    }
    REQUIRE_FALSE(away.restores.empty());
    CHECK(away.events.empty());
    CHECK(away.operations.empty());
}

TEST_CASE_METHOD(PlaybackGames, "A copy whose owner turns back from a werewolf plays no sheathe of its own",
                 "[copies][equipment][animation][req:features/actors:E5][req:general/same-on-every-game:R4]")
{
    auto owner = Dressed(first);
    owner.looks.race = 0xCDD84;
    owner.hands = {};
    owner.state.drawn = true;
    host.Actors().Report(owner);
    Frames(12);
    auto point = Loop();
    point.next.stream.body = first;
    auto& local = home.local.at(first.actor);
    home.Emit(local, point);
    Frames(5);
    const auto& shown = awayActors.actors.at(first.actor);
    REQUIRE(shown.state.drawn);
    REQUIRE(away.graphs.contains(first.actor));
    const auto wolf = shown.key;
    awayActors.refuse = BuildStep::Appearance;
    owner.looks.race = 0x13746;
    owner.state.drawn = false;
    host.Actors().Report(owner);
    Frames(5);
    CHECK(shown.state.drawn);
    CHECK(shown.looks.race == 0xCDD84);
    awayActors.refuse.reset();
    guest.Actors().Changed(wolf);
    Frames(12);
    ++local.graph;
    ++point.next.stream.generation;
    point.state = "Standing";
    home.Emit(local, point);
    Frames(6);
    CHECK(shown.key.registration == wolf.registration);
    CHECK(shown.key.graph != wolf.graph);
    CHECK(shown.looks.race == owner.looks.race);
    CHECK_FALSE(shown.state.drawn);
    CHECK(away.graphs.at(first.actor).state == "Standing");
    CHECK(away.events.empty());
}
