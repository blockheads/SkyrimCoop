#include <AnimationObjects.h>
#include <Values/GraphState.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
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
    host.Movement().Report({sample, {}});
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
    guest.Actors().Changed({old, old});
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
    now = 1060;
    sample.tick += 60;
    sample.place.x = 50;
    host.Movement().Report({sample, {}});
    home.Emit(source, {point.next, {Event(43), StepAt(start + 30)}});
    Frames(3);
    now = 1089;
    Frame();
    CHECK(away.events.empty());
    now = 1090;
    Frame();
    CHECK(away.positions.at(guard.actor).x == Approx(30));
    CHECK(away.restores == std::vector{point});
    CHECK(away.events.size() == 1);
    REQUIRE(guest.Graphs().Played().size() == 1);
    CHECK(guest.Graphs().Played().front().tick == start + 30);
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
    guest.Actors().Changed({old, old});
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
    const std::vector<NodePick> match{{61, 1}};
    RecordStep(graph, 900, 0.012f, {}, Loop(), match);
    graph.Generate();
    Frames(3);
    REQUIRE(away.restores.size() == 1);
    REQUIRE(away.picks == match);
    away.picks.clear();
    const auto old = awayActors.actors.at(guard.actor).key;
    awayActors.Rebuild(guard.actor);
    guest.Actors().Changed({old, old});
    Frames(12);
    REQUIRE(graph.WantsPoint());
    RecordStep(graph, 921, 0.016f, {}, {});
    graph.Generate();
    RecordStep(graph, 930, 0.009f, {}, Loop(), match);
    graph.Generate();
    Frames(4);
    REQUIRE(away.restores.size() == 2);
    CHECK(away.picks == match);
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

TEST_CASE_METHOD(PlaybackGames, "A chunked graph keeps the frame delta and repeats a match after idle updates",
                 "[animation][graph-stream][graph-delta][req:features/animation:R3][req:features/animation:E7]")
{
    home.recorder = std::make_unique<GraphRecorder>(source);
    auto& capture = *home.recorder;
    // TimeDelta is a graph input even when the behaviour step spans several frames or skips one.
    const GraphVariables vars{{101, 202, 303, std::bit_cast<uint32_t>(0.016f)}, 4, 9};
    std::vector<GraphVariables> inputs;
    std::vector<int32_t> choices;
    away.onInput = [&](ActorLife, const GraphInput& aInput) {
        if (aInput.kind == GraphOperation::Update)
        {
            inputs.push_back(aInput.variables);
            choices.push_back(NodeChoice(aInput.picks, 61, -1));
        }
    };
    RecordStep(capture, 900, 0.25f, vars, Loop(), {{61, 1}});
    RecordStep(capture, 910, 0.f, vars, {});
    RecordStep(capture, 920, 0.f, vars, {});
    RecordStep(capture, 930, 0.25f, vars, {}, {{61, 1}});
    capture.Generate();
    Frames(4);
    CHECK(away.steps == std::vector{0.25f, 0.f, 0.f, 0.25f});
    CHECK(inputs == std::vector<GraphVariables>(4, vars));
    CHECK(choices == std::vector{1, -1, -1, 1});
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

TEST_CASE("A prop drawn before attachment stays visible when the model takes over",
          "[animation][props][req:features/animation:E9]")
{
    using AnimationObjects::IsDrawn;
    CHECK_FALSE(IsDrawn(false, false, 0));
    CHECK(IsDrawn(true, false, 0));
    CHECK(IsDrawn(false, true, 0));
    CHECK_FALSE(IsDrawn(false, true, 1));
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

// An event sent between updates enters states at once (63591). Their enter events wait for the drain (63583) that
// follows the next update, and 63588 hands them to the prop handlers after that.
TEST_CASE_METHOD(PlaybackGames, "A point asked for as a miner starts to dig still brings the pickaxe",
                 "[animation][props][replay-start][req:features/animation:E9][req:features/animation:E11]")
{
    home.recorder = std::make_unique<GraphRecorder>(source);
    auto& recorder = *home.recorder;
    const std::vector<GraphProp> pickaxe{{203139, true}};
    std::vector<GraphProp> held;
    int32_t waiting = 4; // the dig was entered since the last update
    for (int step = 0; step < 3; ++step)
    {
        std::optional<GraphPoint> point;
        if (recorder.WantsPoint() && CanTakePoint(false, false, waiting))
        {
            point = Loop();
            point->props = held;
        }
        RecordStep(recorder, now - 100, .016f, {}, std::move(point));
        if (std::exchange(waiting, 0))
            held = pickaxe;
        Frames(3);
        now += 16;
    }
    REQUIRE(away.restores.size() == 1);
    CHECK(away.props[guard.actor] == pickaxe);
}

TEST_CASE_METHOD(PlaybackGames, "A copy's replayed swing falls silent when its owner's does",
                 "[animation][copies][stealth][req:features/animation:R3]")
{
    const auto point = Loop();
    Point(point);
    home.Swing(guard.actor);
    home.Emit(source, {point.next, {Event(FakePlayback::kSwing), StepAt(920)}});
    Frames(4);
    REQUIRE(away.noise[guard.actor].value == 50);
    const auto elapse = [&](int aFrames) {
        for (int i = 0; i < aFrames; ++i)
            for (auto* game : {&home, &away})
                game->UpdateAI(guard.actor, .25f);
    };
    elapse(10);
    CHECK(home.noise[guard.actor].value == 50);
    CHECK(away.noise[guard.actor] == home.noise[guard.actor]);
    elapse(11);
    CHECK(home.noise[guard.actor].value == 0);
    CHECK(away.noise[guard.actor] == home.noise[guard.actor]);
}

TEST_CASE_METHOD(PlaybackGames, "A guest's own scene puts its package on a copy, which keeps its idle package",
                 "[copies][scenes]")
{
    Point(Loop());
    Frames(2);
    for (auto* game : {&home, &away})
    {
        game->PutPackage(guard.actor, FakePlayback::kDoNothing);
        game->PutPackage(guard.actor, FakePlayback::kScenePackage);
    }
    CHECK(home.running.at(guard.actor) == FakePlayback::kScenePackage);
    CHECK(away.running.at(guard.actor) == FakePlayback::kDoNothing);
}

TEST_CASE_METHOD(PlaybackGames, "A guest's game survives a copy unloading with an interrupted package",
                 "[copies][population]")
{
    Point(Loop());
    Frames(2);
    // The guest joined while the NPC talked. The host's save carried its own package.
    for (auto* game : {&home, &away})
    {
        game->PutPackage(guard.actor, FakePlayback::kDoNothing);
        game->stored[guard.actor] = FakePlayback::kScenePackage;
        game->EndInterrupt(guard.actor);
        CHECK_FALSE(game->crashed);
    }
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
                 "[equipment][animation][players][weapon-draw]"
                 "[req:features/actors:E5][req:general/same-on-every-game:R4]")
{
    const auto body = GENERATE(guard, first);
    auto owner = Dressed(body);
    host.Actors().Report(owner);
    Frames(9);
    auto& shown = awayActors.actors.at(body.actor);
    const auto startStream = [&] {
        const auto& local = home.local.at(body.actor);
        auto point = Loop(local.graph);
        point.next.stream.body = body;
        home.captured = point;
        home.Emit(local, point);
        Frames(2);
    };
    const bool before = GENERATE(true, false);
    if (before)
        startStream();
    for (const bool drawn : {false, true})
    {
        owner.state.drawn = drawn;
        host.Actors().Report(owner);
        Frames(5);
        REQUIRE(shown.state.drawn == drawn);
        // A state of 2 still reads sheathed, and 5 still reads drawn. Neither has reached its end.
        shown.weaponChanging = true;
        if (!before && !drawn)
            startStream();
        Frames(5);
        CHECK_FALSE(shown.weaponChanging);
        CHECK(shown.state.drawn == drawn);
        CHECK(shown.hands == owner.hands);
    }
    REQUIRE_FALSE(away.restores.empty());
    CHECK(away.events.empty());
    CHECK(away.operations.empty());
}

TEST_CASE_METHOD(PlaybackGames, "A rebuilt Vampire Lord resumes the hovering graph without a second toggle",
                 "[copies][animation][req:features/actors:E10][req:features/animation:R3]")
{
    auto owner = Dressed(first);
    owner.looks.race = 0x0200283a;
    owner.inventory = {{ItemId{0x02011a84}, 1, true}};
    owner.hands = {};
    awayActors.racesWithoutFaceMaterial.insert(owner.looks.race);
    awayActors.refuse = BuildStep::Paint;
    host.Actors().Report(owner);
    Frames(10);
    home.recorder = std::make_unique<GraphRecorder>(home.local.at(first.actor));
    auto& graph = *home.recorder;
    constexpr uint16_t toggle = 41; // Stand-in for the owner's LevitationToggle event ID.
    GraphState::Node loop;
    loop.Id = 7;
    loop.Activated = true;
    loop.State = "Grounded";
    auto point = Loop();
    point.state = GraphState::Encode({loop});
    const GraphVariables grounded{{0}};
    const GraphVariables hovering{{1}};
    RecordStep(graph, 900, .01f, grounded, point);
    graph.Generate();
    graph.Event(toggle, grounded);
    RecordStep(graph, 910, .01f, hovering, {});
    graph.Generate();
    Frames(5);
    REQUIRE(away.events.size() == 1);
    CHECK(away.events.front().first == toggle);

    const auto& copy = awayActors.actors.at(first.actor);
    REQUIRE(copy.inventory == std::vector{Garment{ItemId{0x02011a84}, 1, true}});
    const auto old = copy.key;
    awayActors.calls.clear();
    awayActors.Rebuild(first.actor);
    guest.Actors().Changed({old, copy.key});
    Frames(12);
    CHECK(std::ranges::count(awayActors.calls, BuildStep::Inventory) == 0);
    REQUIRE(graph.WantsPoint());
    loop.State = "Hover";
    loop.Sync.IsCyclic = true;
    loop.Sync.LocalTime = .25f;
    point.state = GraphState::Encode({loop});
    RecordStep(graph, 920, .01f, hovering, point);
    graph.Generate();
    Frames(5);
    REQUIRE(away.restores.size() == 2);
    CHECK(away.restores.back().state == point.state);
    CHECK(away.restores.back().variables == hovering);
    const auto played = guest.Graphs().Played();
    REQUIRE(played.size() == 1);
    CHECK(played.front().actor == copy.key);
    CHECK(away.events.size() == 1);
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
    guest.Actors().Changed({wolf, wolf});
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

TEST_CASE_METHOD(PlaybackGames, "An idle already eight frames into its loop keeps drawing the owner's clips",
                 "[animation][replay-picks][req:features/animation:R3][req:general/arriving-later:R3]")
{
    GraphState::Node loop;
    loop.Id = 9;
    loop.Sync.LocalTime = 8.f / 60.f;
    loop.Sync.IsCyclic = true;
    loop.State = "CounterArms";
    auto point = Loop(1, now - 100);
    point.state = GraphState::Encode({loop});
    point.variables = {{1}, 0x7DE6C53E, 1};
    Point(point);
    REQUIRE(away.restores.size() == 1);
    const auto& restored = away.restores.front();
    std::vector<GraphState::Node> nodes;
    REQUIRE(GraphState::Decode(restored.state, nodes));
    REQUIRE(nodes.size() == 1);
    REQUIRE(nodes.front().State == loop.State);
    int ownerPhase = 8;
    int copyPhase = static_cast<int>(std::round(nodes.front().Sync.LocalTime * 60.f));
    int apart{};
    std::vector<uint32_t> ownerDraws, copyDraws;
    away.onInput = [&](ActorLife, const GraphInput& aStep) {
        if (aStep.kind == GraphOperation::Update && ++copyPhase % 48 == 0)
            copyDraws.push_back(aStep.variables.random % 3);
    };
    auto cursor = point.next;
    auto random = point.variables.seed;
    constexpr int frames = 330;
    for (int i = 0; i < frames; ++i)
    {
        now += 17;
        auto step = StepAt(now);
        step.step = .017f;
        random = random * 1664525u + 1013904223u;
        step.variables = {{1}, point.variables.seed, random};
        if (++ownerPhase % 48 == 0)
            ownerDraws.push_back(random % 3);
        home.Emit(source, {cursor, {step, {GraphOperation::Generate}}});
        cursor.operation += 2;
        ++cursor.update;
        Frame();
        apart += ownerDraws.size() != copyDraws.size();
    }
    REQUIRE(copyDraws.size() >= 6);
    REQUIRE(ownerDraws.size() >= copyDraws.size());
    CHECK(std::equal(copyDraws.begin(), copyDraws.end(), ownerDraws.begin()));
    CHECK(apart * 4 < frames);
    CHECK(away.events.empty());
    CHECK(away.restores.size() == 1);
}

TEST_CASE_METHOD(PlaybackGames, "A blend resumes its stored child, generated change or frozen direction",
                 "[animation][replay-start][req:features/animation:E11]")
{
    const int mode = GENERATE(0, 1, 2);
    GraphState::Node blend;
    blend.Id = 12;
    blend.Activated = true;
    blend.Check = GraphState::Check("hkbBlenderGenerator", "Walk");
    blend.State = mode == 1 ? "Right" : "Left";
    if (mode == 2)
        blend.Runtime = "Forward";
    auto point = Loop();
    point.activeNodesChanged = mode == 1;
    point.state = GraphState::Encode({blend});
    // The current variable would choose a fourth child on a fresh activation.
    point.variables.words = {3};
    Point(point);
    home.Emit(source, {point.next, {StepAt(925)}});
    Frames(3);
    REQUIRE(away.restores.size() == 1);
    const auto& seen = away.graphs.at(guard.actor);
    std::vector<GraphState::Node> nodes;
    REQUIRE(GraphState::Decode(seen.state, nodes));
    REQUIRE(nodes.size() == 1);
    const auto& node = nodes.front();
    REQUIRE(node.Activated);
    REQUIRE(node.Check == blend.Check);
    CHECK(node.State == blend.State);
    CHECK(seen.activeNodesChanged == (mode == 1));
    CHECK(node.Runtime == blend.Runtime);
    CHECK(seen.tick == 925);
}

TEST_CASE_METHOD(PlaybackGames, "A requested point waits out both unsafe cyclic blend modes",
                 "[animation][replay-start][req:features/animation:E11]")
{
    home.recorder = std::make_unique<GraphRecorder>(source);
    auto& recorder = *home.recorder;
    for (const auto mode : std::array<uint8_t, 3>{3, 2, 1})
    {
        auto point = Loop();
        if (!GraphState::CarriesCyclicMode(mode))
            point.state.clear();
        RecordStep(recorder, now - 100, .016f, {}, point);
        Frames(3);
        CHECK(recorder.WantsPoint() == (mode != 1));
        CHECK(away.restores.size() == (mode == 1 ? 1 : 0));
        now += 16;
    }
    CHECK(away.steps == std::vector{.016f});
}

TEST_CASE_METHOD(PlaybackGames, "A seated point beats the old entrance and cannot undo a later stand",
                 "[animation][replay-start][req:features/animation:R3][req:general/arriving-later:R3]")
{
    auto seat = Loop();
    seat.variables.sit = 3;
    seat.state = "Sitting";
    Point(seat);
    REQUIRE(away.graphs.at(guard.actor).variables.sit == 3);
    REQUIRE(away.graphs.at(guard.actor).state == "Sitting");
    auto stand = StepAt(925);
    stand.variables.sit = 0;
    home.Emit(source, {seat.next, {Event(82), stand}});
    Frames(3);
    home.Emit(source, seat);
    now += 250;
    Frames(3);
    CHECK(away.graphs.at(guard.actor).variables.sit == 0);
    CHECK(away.restores.size() == 1);
    REQUIRE(away.events.size() == 1);
    CHECK(away.events.front().first == 82);
}

TEST_CASE_METHOD(PlaybackGames, "A delayed movement event cannot reopen a completed sheathe",
                 "[animation][replay-weapon][req:features/actors:E5]")
{
    auto actor = Dressed(guard);
    actor.state.drawn = false;
    host.Actors().Report(actor);
    Frames(5);
    auto point = Loop();
    point.state = "Moving";
    if (GENERATE(true, false))
    {
        away.project = 91;
        Point(point);
        CHECK(away.restores.empty());
        away.project = point.project;
    }
    else
        Point(point);
    home.Emit(source, {point.next, {Event(20), StepAt(920)}});
    Frames(6);
    REQUIRE(away.events.size() == 1);
    const auto& shown = awayActors.actors.at(guard.actor);
    CHECK_FALSE(shown.state.drawn);
    CHECK_FALSE(shown.weaponChanging);
    CHECK(shown.hands == actor.hands);
}

TEST_CASE_METHOD(PlaybackGames, "The player record drives sneak through both transitions on a running stream",
                 "[animation][actor-state][req:general/same-on-every-game:R4]")
{
    auto actor = Dressed(first);
    actor.state.sneaking = false;
    host.Actors().Report(actor);
    Frames(8);
    const auto key = home.local.at(first.actor);
    home.recorder = std::make_unique<GraphRecorder>(key);
    for (const bool sneak : {true, false})
    {
        actor.state.sneaking = sneak;
        host.Actors().Report(actor);
        const auto tick = now - 90;
        auto& recorder = *home.recorder;
        RecordStep(recorder, tick, .025f, {}, recorder.WantsPoint() ? std::optional(Loop()) : std::nullopt);
        Frames(5);
        CHECK(awayActors.actors.at(first.actor).state.sneaking == sneak);
        REQUIRE(guest.Graphs().Played().size() == 1);
        CHECK(guest.Graphs().Played().front().tick == tick);
        now += 25;
    }
    CHECK(away.restores.size() == 1);
    CHECK(away.events.empty());
}

TEST_CASE_METHOD(PlaybackGames, "A replayed knock leads its first body sample and gets up on the same stream",
                 "[animation][knock][req:features/animation:R3][req:features/animation:E13][req:features/physics:E8]")
{
    away.eventNames = {{40, GraphEvent::Ragdoll}, {41, GraphEvent::GetUpBegin}};
    const bool physicsFirst = GENERATE(true, false);
    auto& knock = away.knock[guard.actor];
    auto point = Loop();
    Point(point);
    int32_t child = -1;
    away.onInput = [&](ActorLife, const GraphInput& aInput) {
        if (aInput.kind == GraphOperation::Update)
            child = NodeChoice(aInput.picks, 36, 0); // Local ragdoll favours face up.
    };
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        if (attempt)
        {
            point = Loop(2, now - 100);
            Point(point);
        }
        if (physicsFirst)
            knock = 2;
        const auto tick = now - 80;
        home.Emit(source, {point.next, {Event(40), StepAt(tick)}});
        Frames(2);
        REQUIRE_FALSE(away.events.empty());
        REQUIRE(away.events.back().first == 40);
        CHECK(knock == 2);
        CHECK(guest.Graphs().Played().size() == 1);
        auto cursor = point.next;
        cursor.operation += 2;
        ++cursor.update;
        auto getUp = StepAt(tick + 125);
        getUp.picks = {{17, 0}, {36, 1}};
        home.Emit(source, {cursor, {StepAt(tick + 100), Event(41), getUp, {GraphOperation::Generate}}});
        now += 150;
        Frames(3);
        CHECK(knock == 5);
        CHECK(child == 1);
        CHECK(away.restores.size() == static_cast<size_t>(attempt + 1));
        REQUIRE(guest.Graphs().Played().size() == 1);
        CHECK(guest.Graphs().Played().front().tick == getUp.tick);
        knock = 0; // 42880 completes the get-up.
    }
    CHECK(std::ranges::count(away.bodyChanges, GraphEvent::Ragdoll) == (physicsFirst ? 0 : 2));
    CHECK(std::ranges::count(away.bodyChanges, GraphEvent::GetUpBegin) == 2);
    CHECK(away.resumed.empty());
}

TEST_CASE_METHOD(PlaybackGames, "A worker's ragdoll event cannot knock down the next model",
                 "[animation][knock][lifetime][req:general/once:R3]")
{
    away.eventNames[40] = GraphEvent::Ragdoll;
    Point(Loop());
    away.deferGraph = true;
    home.Emit(source, {Loop().next, {Event(40), StepAt(920)}});
    Frames(3);
    const auto job = away.scheduled.lock();
    REQUIRE(job);
    const auto key = awayActors.actors.at(guard.actor).key;
    REQUIRE(job->Execute(key, away) == GraphResult::Applied);
    awayActors.Rebuild(guard.actor);
    guest.Actors().Changed({key, key});
    Frames(4);
    CHECK(away.bodyChanges.empty());
}

TEST_CASE_METHOD(PlaybackGames, "A restored graph holds the skeleton until a new generate refills the pose track",
                 "[animation][audio][replay-graph][req:features/animation:E14]")
{
    Point(Loop());
    auto cursor = Loop().next;
    auto& skeleton = away.skeletons.at(guard.actor);
    for (int i = 0; i < 5; ++i)
    {
        home.Emit(source, {cursor, {StepAt(now - 80), {GraphOperation::Generate}}});
        Frames(3);
        REQUIRE_FALSE(skeleton.cleared);
        const auto written = skeleton.writes;
        REQUIRE(written > 0);
        const auto last = skeleton.bone.translation[0];
        skeleton.cleared = true; // 63602 clears both outputs while the old skeleton is still visible.
        now += 25;
        Frame();
        CHECK(skeleton.writes == written);
        CHECK(skeleton.bone.translation[0] == last);
        cursor.operation += 2;
        ++cursor.update;
    }
}

TEST_CASE_METHOD(PlaybackGames, "A point waits past pair teardown for both the kill and clip to end",
                 "[animation][kill-move][req:features/animation:R3]")
{
    home.recorder = std::make_unique<GraphRecorder>(source);
    auto& graph = *home.recorder;
    RecordStep(graph, 900, .025f, {}, Loop());
    Frames(4);
    REQUIRE(away.restores.size() == 1);
    const auto old = awayActors.actors.at(guard.actor).key;
    awayActors.Rebuild(guard.actor);
    guest.Actors().Changed({old, old});
    Frames(8);
    REQUIRE(graph.WantsPoint());
    const auto capture = [&](bool aPair, bool aKill, bool aClip) {
        now += 100;
        const bool take = graph.WantsPoint() && CanTakePoint(aPair, aKill, 0) && !aClip;
        RecordStep(graph, now - 100, .1f, {}, take ? std::optional(Loop()) : std::nullopt);
        Frames(3);
    };
    capture(true, true, true);
    for (int i = 0; i < 10; ++i)
        capture(false, true, false);
    capture(false, false, true);
    CHECK(away.restores.size() == 1);
    CHECK(guest.Graphs().Played().empty());
    REQUIRE(graph.WantsPoint());
    capture(false, false, false);
    REQUIRE(away.restores.size() == 2);
    CHECK(away.restores.back().tick == now - 100);
    CHECK(guest.Graphs().Played().size() == 1);
}

TEST_CASE_METHOD(PlaybackGames, "A worker receiving a burst of events generates the final step before yielding",
                 "[animation][graph-stream][req:features/animation:R3]")
{
    Point(Loop());
    away.deferGraph = true;
    GraphRun burst{Loop().next};
    for (uint16_t id = 1; id <= 63; ++id)
        burst.inputs.push_back(Event(id));
    burst.inputs.push_back(StepAt(920));
    burst.inputs.push_back({GraphOperation::Generate});
    burst.inputs.push_back(StepAt(930));
    home.Emit(source, std::move(burst));
    Frames(3);
    const auto job = away.scheduled.lock();
    REQUIRE(job);
    REQUIRE(job->Execute(awayActors.actors.at(guard.actor).key, away) == GraphResult::Applied);
    REQUIRE(away.events.size() == 63);
    REQUIRE(away.steps.size() == 1);
    CHECK(away.operations.back() == GraphOperation::Generate);
    away.deferGraph = false;
    Frames(2);
    CHECK(away.steps.size() == 2);
}

TEST_CASE_METHOD(PlaybackGames, "A restored actor waits for every held clip slot before the first event",
                 "[animation][clip-lifetime][req:features/animation:E6]")
{
    auto point = Loop();
    point.clips = {{3, "Look"}, {4, "Sit"}, {47, "Turn"}};
    Point(point);
    REQUIRE(away.jobs.size() == 3);
    home.Emit(source, {point.next, {Event(5), StepAt(920)}});
    const auto last = away.TakeJob();
    away.TakeJob().Complete(2);
    away.TakeJob().Complete(3);
    Frames(4);
    CHECK(away.restores.empty());
    CHECK(away.events.empty());
    last.Complete(1);
    Frames(4);
    CHECK(away.bound.size() == 3);
    CHECK(away.restores == std::vector{point});
    CHECK(away.events.size() == 1);
    CHECK(away.steps.size() == 1);
}
