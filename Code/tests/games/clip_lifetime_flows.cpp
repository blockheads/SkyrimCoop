#include <Animation/GraphReference.h>
#include <ScopedSet.h>
#include <animation/ClipExchange.h>
#include <fake/PlaybackGames.h>
#include <latch>
#include <thread>
using namespace Coop;
using namespace Coop::Tests;

namespace
{
GraphPoint Idle(uint64_t aStream, const std::string& aName)
{
    auto point = Loop(aStream);
    point.clips.push_back({47, aName});
    return point;
}
} // namespace

TEST_CASE_METHOD(PlaybackGames, "A copy deleted while its movement idle's clips load leaves no load on its lock",
                 "[animation][clip-lifetime][req:features/animation:E6][held-clip-loads]")
{
    Point(Idle(1, "Carry"));
    REQUIRE(away.jobs.size() == 1);
    const auto job = away.TakeJob();
    // The worker has both addresses before the actor is gone.
    host.Actors().RetireNpc(guard);
    Frames(3);
    REQUIRE_FALSE(awayActors.actors.contains(guard.actor));
    std::latch locked(1), release(1);
    std::jthread worker([&] {
        job.reader->set = 44;
        locked.count_down();
        release.wait();
        job.reader->unlocked.store(true);
    });
    locked.wait();
    guest.BetweenFrames();
    CHECK(away.released.empty());
    release.count_down();
    worker.join();
    Frames(2);
    CHECK(away.bound.empty());
    CHECK(away.released == std::vector<uint64_t>{44});
    CHECK(away.restores.empty());
}

TEST_CASE_METHOD(PlaybackGames,
                 "A copy's second instant idle while its first's clips load leaves the first's callback live",
                 "[animation][clip-lifetime][req:features/animation:E6][next-clip-load]")
{
    Point(Idle(1, "Lift"));
    REQUIRE(away.jobs.size() == 1);
    const auto firstJob = away.TakeJob();
    Point(Idle(2, "Carry"));
    Point(Idle(3, "Lower"));
    REQUIRE(away.queued == std::vector<std::string>{"Lift"});
    {
        firstJob.reader->set = 12;
        guest.BetweenFrames();
        CHECK(away.released.empty());
    }
    firstJob.reader->unlocked.store(true);
    Frame();
    REQUIRE(away.jobs.size() == 1);
    CHECK(away.queued == std::vector<std::string>{"Lift", "Lower"});
    CHECK(away.released == std::vector<uint64_t>{12});
    away.TakeJob().Complete(13);
    Frames(3);
    CHECK(away.bound == std::vector<std::string>{"Lower"});
    REQUIRE(away.restores.size() == 1);
    CHECK(away.restores.front() == Idle(3, "Lower"));
}

TEST_CASE_METHOD(PlaybackGames, "A clip can complete synchronously and reenter the main loop before queue returns",
                 "[animation][clip-lifetime][req:features/animation:E6][deferred-clips]")
{
    away.synchronous = true;
    away.onQueue = [&] {
        guest.BetweenFrames();
        guest.UpdateAt(now);
        CHECK(away.bound.empty());
        CHECK(away.restores.empty());
    };
    const auto point = Idle(1, "Chop");
    home.Emit(source, point);
    Frame();
    host.UpdateAt(now);
    for (auto& packet : host.Outgoing())
        guest.Bind(ana).Receive(std::move(packet.bytes));
    guest.UpdateAt(now);
    CHECK(away.queued.empty());
    guest.BetweenFrames();
    REQUIRE(away.queued.size() == 1);
    Frames(3);
    CHECK(away.restores == std::vector{point});
    CHECK(away.bound == std::vector<std::string>{"Chop"});
}

TEST_CASE_METHOD(PlaybackGames, "An action without animation files does not hold a copy's pose",
                 "[animation][clip-lifetime][arrival-pose][req:features/animation:E6]")
{
    // A counter keeper's last action is IdleBarCounterWipe, for which Skyrim reads nothing.
    away.noFiles = {"Wipe"};
    auto point = Idle(1, "Enter");
    point.clips.push_back({3, "Wipe"});
    Point(point);
    REQUIRE(away.jobs.size() == 1);
    CHECK(away.restores.empty());
    away.TakeJob().Complete(5);
    Frames(3);
    CHECK(away.bound == std::vector<std::string>{"Enter"});
    CHECK(away.restores == std::vector{point});
    // The owner starts it again later in its stream.
    unsigned sent{};
    away.onInput = [&](ActorLife, const GraphInput& acInput) { sent += acInput.event == 8; };
    GraphInput load{GraphOperation::Load};
    load.clip = {3, "Wipe"};
    home.Emit(source, {point.next, {load, Event(8), StepAt(930)}});
    Frames(4);
    CHECK(sent == 1);
    CHECK(away.restores.size() == 1);
}

TEST_CASE_METHOD(PlaybackGames, "A stale file result cannot bind to a rebuilt graph at the same form",
                 "[animation][clip-lifetime][req:features/animation:E6][lifetime]")
{
    Point(Idle(1, "Lift"));
    REQUIRE(away.jobs.size() == 1);
    const auto old = awayActors.actors.at(guard.actor).key;
    awayActors.Rebuild(guard.actor);
    guest.Actors().Changed({old, old});
    away.TakeJob().Complete(71);
    Frame();
    CHECK(away.released == std::vector<uint64_t>{71});
    CHECK(away.bound.empty());
    away.synchronous = true;
    Frames(15);
    REQUIRE(away.bound.size() == 1);
    CHECK(away.restores.size() == 1);
}

TEST_CASE_METHOD(PlaybackGames,
                 "A copy's interaction ending while its next idle's clips load leaves no load on a freed callback",
                 "[animation][clip-lifetime][req:features/animation:E6]")
{
    Point(Idle(1, "Idle"));
    REQUIRE(away.jobs.size() == 1);
    away.TakeJob().Complete(1);
    Frames(2);
    REQUIRE(away.bound.size() == 1);
    GraphInput load{GraphOperation::Load};
    load.clip = {4, "Hammer"};
    home.Emit(source, {Loop().next, {load, Event(8), StepAt(930)}});
    Frames(2);
    REQUIRE(away.jobs.size() == 1);
    Point(Loop(2));
    away.TakeJob().Complete(13);
    Frames(2);
    CHECK(away.released == std::vector<uint64_t>{13});
    CHECK(away.events.empty());
    CHECK(away.bound.size() == 1);
}

TEST_CASE("World teardown detaches pending file readers until the engine releases their storage",
          "[animation][clip-lifetime][infrastructure]")
{
    FakeCopies actors;
    FakeInventory bag;
    FakePlayback native(actors);
    {
        PlaybackGames p;
        p.Point(Idle(1, "Idle"));
        Game late(world, cy, ana, third, {.inventory = bag, .copies = &actors, .animation = &native});
        REQUIRE(p.host.Join(cy, {third}));
        for (auto& packet : p.host.Outgoing())
            late.Bind(ana).Receive(std::move(packet.bytes));
        for (int i = 0; i < 10; ++i)
        {
            late.UpdateAt(1000);
            late.BetweenFrames();
        }
        REQUIRE(native.jobs.size() == 1);
    }
    CHECK(native.drains == 1);
    CHECK_FALSE(native.Reap());
    REQUIRE(native.jobs.size() == 1);
    native.TakeJob().Complete(91);
    CHECK(native.Reap());
    CHECK(native.released == std::vector<uint64_t>{91});
    CHECK(native.jobs.empty());
    CHECK(native.bound.empty());
}

TEST_CASE("Teardown lets a worker finish a clip it has already taken from the queue",
          "[animation][clip-lifetime][infrastructure]")
{
    FakeCopies actors;
    FakePlayback native(actors);
    native.local[guard.actor] = source;
    ClipQueue queue;
    const auto ticket = queue.Request(source, {4, "Carry"});
    queue.BetweenFrames(native);
    REQUIRE(native.jobs.size() == 1);
    const auto job = native.TakeJob();
    std::latch draining(1);
    native.onDrain = [&] { draining.count_down(); };
    std::jthread worker([&] {
        draining.wait();
        job.Complete(92);
    });
    queue.Shutdown(native);
    worker.join();
    CHECK(ticket->result == ClipResult::Superseded);
    CHECK(native.Reap());
    CHECK(native.released == std::vector<uint64_t>{92});
    CHECK(native.bound.empty());
}

TEST_CASE("Closing a world unpublishes gameplay views before the native drain calls back",
          "[animation][clip-lifetime][infrastructure][engine-scheduling]")
{
    FakeInventory bag;
    FakeCopies copies;
    FakePlayback native(copies);
    {
        Game game(world, ana, ana, first, {.inventory = bag, .copies = &copies, .animation = &native});
        native.onDrain = [&] {
            CHECK_FALSE(game.Actors().Status());
            CHECK_FALSE(game.Items().Status());
            game.UpdateAt(0);
            game.BetweenFrames();
        };
    }
    CHECK(native.drains == 1);
}

TEST_CASE_METHOD(PlaybackGames, "An unavailable clip cannot request another graph every round trip",
                 "[animation][clip-lifetime][req:features/animation:E6]")
{
    away.refuse = true;
    Point(Idle(1, "Unloaded"));
    Frames(100);
    CHECK(away.attempts <= 2);
    CHECK(away.restores.empty());
    away.refuse = false;
    away.synchronous = true;
    now += 4000;
    Frames(15);
    CHECK(away.restores.size() == 1);
}

TEST_CASE("Only the newest clip request waiting for a busy slot may load",
          "[animation][clip-lifetime][next-clip-load][req:features/animation:E6]")
{
    FakeCopies actors;
    FakePlayback native(actors);
    native.local[guard.actor] = source;
    ClipQueue queue;
    auto first = queue.Request(source, {4, "Sit"});
    CHECK(native.queued.empty());
    queue.BetweenFrames(native);
    REQUIRE(native.jobs.size() == 1);
    const auto load = native.TakeJob();
    first.reset();
    const auto replaced = queue.Request(source, {4, "Drink"});
    const auto newest = queue.Request(source, {4, "Eat"});
    CHECK(replaced->result == ClipResult::Superseded);
    queue.BetweenFrames(native);
    CHECK(native.queued == std::vector<std::string>{"Sit"});
    load.Complete(10);
    queue.BetweenFrames(native);
    CHECK(native.queued == std::vector<std::string>{"Sit", "Eat"});
    CHECK(native.released == std::vector<uint64_t>{10});
    REQUIRE(native.jobs.size() == 1);
    native.TakeJob().Complete(11);
    queue.BetweenFrames(native);
    CHECK(newest->result == ClipResult::Bound);
    CHECK(native.bound == std::vector<std::string>{"Eat"});
    CHECK(native.readers.empty());
}

TEST_CASE("A clip released before the next frame leaves no job on the actor",
          "[animation][clip-lifetime][deferred-clips][req:features/animation:E6]")
{
    FakeCopies actors;
    FakePlayback native(actors);
    native.local[guard.actor] = source;
    ClipQueue queue;
    auto ticket = queue.Request(source, {3, "Carry"});
    SECTION("The owner withdraws its request")
    {
        ticket.reset();
    }
    SECTION("The reference is already gone")
    {
        native.local.clear();
    }
    queue.BetweenFrames(native);
    CHECK(native.attempts == 0);
    CHECK(native.readers.empty());
    if (ticket)
        CHECK(ticket->result == ClipResult::Failed);
}

TEST_CASE_METHOD(PlaybackGames, "A turn with no file request keeps the counter idle and its drawn hammer",
                 "[animation][clip-lifetime][req:features/animation:E6][req:features/animation:E9]")
{
    const bool midIdle = GENERATE(true, false);
    const int manager{};
    ActorClipSets sets;
    const ClipSet idle{3, "IdleCounter"};
    auto point = Loop();
    point.state = "CounterLoop";
    point.props = {{0x727a7, true}};
    if (midIdle)
    {
        sets.Record(&manager, idle);
        point.clips = sets.Held(&manager);
    }
    Point(point);
    if (!midIdle)
    {
        GraphInput load{GraphOperation::Load};
        load.clip = idle;
        home.Emit(source, {point.next, {load, Event(9), StepAt(910)}});
        Frames(2);
        point.next.operation += 3;
        ++point.next.update;
    }
    REQUIRE(away.jobs.size() == 1);
    CHECK(away.events.empty());
    away.TakeJob().Complete(12);
    Frames(4);
    REQUIRE(away.bound == std::vector<std::string>{"IdleCounter"});
    CHECK(away.props.at(guard.actor) == point.props);
    home.Emit(source, {point.next, {Event(11), StepAt(920), {GraphOperation::Generate}, StepAt(935)}});
    Frames(4);
    CHECK(away.queued == away.bound);
    REQUIRE_FALSE(away.events.empty());
    CHECK(away.events.back().first == 11);
    CHECK(away.events.size() == (midIdle ? 1 : 2));
    CHECK(away.graphs.at(guard.actor).tick == 935);
    CHECK(away.props.at(guard.actor) == point.props);
}

TEST_CASE_METHOD(PlaybackGames, "A copy that walks into another cell still has its furniture idle's files there",
                 "[animation][clip-lifetime][walk-to-furniture][req:features/animation:E6]")
{
    auto walk = Start();
    auto point = Loop();
    Point(point);
    // The owner loads the idle as its NPC sets off (39291 through 43622), seconds before it arrives.
    GraphInput load{GraphOperation::Load};
    load.clip = {4, "IdleChairFrontEnter"};
    home.Emit(source, {point.next, {load, StepAt(910)}});
    Frames(2);
    REQUIRE(away.jobs.size() == 1);
    away.TakeJob().Complete(12);
    Frames(4);
    REQUIRE(away.bound == std::vector<std::string>{"IdleChairFrontEnter"});
    walk.tick = 960;
    walk.place = {SubjectId{987}, 4100, 20};
    host.Movement().Change({MotionChange::Teleport, walk});
    Frames(4);
    REQUIRE(away.positions.at(guard.actor).cell == walk.place.cell);
    away.idles[9] = "IdleChairFrontEnter";
    point.next.operation += 2;
    ++point.next.update;
    home.Emit(source, {point.next, {Event(9), StepAt(935)}});
    Frames(4);
    REQUIRE(away.events.size() == 1);
    CHECK(away.skippedIdles.empty());
}

TEST_CASE_METHOD(PlaybackGames, "A second resident at the retired manager address starts without the old idle",
                 "[animation][clip-lifetime][req:features/animation:E6]")
{
    const int manager{};
    ActorClipSets sets;
    sets.Record(&manager, {3, "IdleCounter"});
    auto point = Loop();
    point.clips = sets.Held(&manager);
    away.synchronous = true;
    Point(point);
    Frames(4);
    REQUIRE(away.bound.size() == 1);
    host.Actors().RetireNpc(guard);
    sets.Forget(&manager);
    Frames(4);
    REQUIRE_FALSE(awayActors.actors.contains(guard.actor));
    constexpr ActorLife next{SubjectId{0x1012345679}, LifeId{43}};
    auto key = source;
    key.body = next;
    home.local[next.actor] = key;
    host.Actors().Report(Dressed(next));
    Frames(8);
    point.next.stream.body = next;
    point.clips = sets.Held(&manager);
    home.Emit(key, point);
    Frames(5);
    REQUIRE(away.graphs.at(next.actor).clips.empty());
    CHECK(away.queued == std::vector<std::string>{"IdleCounter"});
}

TEST_CASE("A graph lookup releases every returned reference after the last locked operation",
          "[animation][graph-safety][req:features/animation:R1]")
{
    struct Graph
    {
        bool locked{};
        bool releasedUnderLock{};
        int releases{};
        void Release()
        {
            releasedUnderLock |= locked;
            ++releases;
        }
    } graph;
    const bool found = GENERATE(false, true);
    const bool returned = GENERATE(false, true);
    const bool success = GENERATE(false, true);
    int calls{};
    const auto get = [&](Graph** apGraph) {
        *apGraph = returned ? &graph : nullptr;
        return found;
    };
    const auto work = [&](Graph* apGraph) {
        ++calls;
        CHECK(apGraph == &graph);
        CHECK(graph.releases == 0);
        const ScopedSet locked(graph.locked, true);
        return success;
    };
    const bool result = WithGraphReference<Graph>(get, work);
    CHECK(result == (found && returned && success));
    CHECK(calls == static_cast<int>(found && returned));
    CHECK(graph.releases == static_cast<int>(returned));
    CHECK_FALSE(graph.releasedUnderLock);
}

TEST_CASE_METHOD(PlaybackGames, "A newer point on the same graph can use its pending clip reader",
                 "[animation][clip-lifetime][arrival-pose][req:features/animation:E6]")
{
    auto point = Idle(1, "Turn");
    Point(point);
    REQUIRE(away.jobs.size() == 1);
    const auto job = away.TakeJob();
    ++point.next.operation;
    ++point.next.update;
    ++point.tick;
    point.state = "TurnHalfway";
    Point(point);
    job.Complete(12);
    Frames(3);
    CHECK(away.queued == std::vector<std::string>{"Turn"});
    CHECK(away.released.empty());
    CHECK(away.bound == std::vector<std::string>{"Turn"});
    CHECK(away.restores == std::vector{point});
}

TEST_CASE("A matching clip name cannot transfer a reader across replacement graphs",
          "[animation][clip-lifetime][arrival-pose][req:features/animation:E6]")
{
    FakeCopies actors;
    FakePlayback native(actors);
    native.local[guard.actor] = source;
    ClipQueue queue;
    auto old = queue.Request(source, {47, "Turn"});
    queue.BetweenFrames(native);
    const auto pending = native.TakeJob();
    old.reset();
    auto& key = native.local.at(guard.actor);
    ++key.graph;
    const auto replacement = queue.Request(key, {47, "Turn"});
    pending.Complete(11);
    queue.BetweenFrames(native);
    CHECK(native.released == std::vector<uint64_t>{11});
    CHECK(native.bound.empty());
    CHECK(replacement->result == ClipResult::Pending);
    REQUIRE(native.jobs.size() == 1);
    native.TakeJob().Complete(12);
    queue.BetweenFrames(native);
    CHECK(replacement->result == ClipResult::Bound);
}

namespace
{
constexpr uint8_t kSeated = 3;

// A seated owner's steps, each with the pose it generates.
std::vector<GraphInput> Steps(uint64_t aFrom, int aCount)
{
    std::vector<GraphInput> steps;
    for (int i = 1; i <= aCount; ++i)
    {
        steps.push_back(StepAt(aFrom + static_cast<uint64_t>(i) * 25));
        steps.back().variables.sit = kSeated;
        steps.push_back({GraphOperation::Generate});
    }
    return steps;
}

GraphPoint After(GraphPoint aPoint, uint64_t aOperations, uint64_t aUpdates, uint64_t aTick)
{
    aPoint.next.operation += aOperations;
    aPoint.next.update += aUpdates;
    aPoint.tick = aTick;
    aPoint.state = "ForgeLoop@0.9";
    return aPoint;
}

// Frames enough for a refresh's round trip through the host and the owner's next recorded step.
constexpr int kAnswer = 12;

// A copy already shown gets a new point whose files wait (Hod's sync point mid-life).
struct WaitingIdle : PlaybackGames
{
    const GraphPoint waiting = [] {
        auto point = Idle(2, "Sit");
        point.variables.sit = kSeated;
        return point;
    }();
    WaitingIdle()
    {
        Start();
        Point(Idle(1, "Stand"));
        REQUIRE(away.jobs.size() == 1);
        away.TakeJob().Complete(10);
        Frames(4);
        REQUIRE(away.restores.size() == 1);
        REQUIRE(guest.Actors().Waiting().count == 0);
        away.restores.clear();
        Point(waiting);
        REQUIRE(away.jobs.size() == 1);
        REQUIRE(away.restores.empty());
        REQUIRE(guest.Actors().Waiting().count == 0);
    }
    // The held file job ends, and every later one completes at once.
    void ReleaseFiles()
    {
        for (uint64_t set = 20; set < 30 && !away.jobs.empty(); ++set)
        {
            away.TakeJob().Complete(set);
            Frames(3);
        }
        PlayFor(1500);
    }
};
} // namespace

TEST_CASE_METHOD(WaitingIdle,
                 "A visible copy whose seated idle waited seconds on its files resumes at the owner's newer point",
                 "[animation][clip-lifetime][stale-idle][req:features/animation:R3]")
{
    // Instant_clip_load_replaced: Hod's copy restored a 19 s old point, then fast-forwarded 19 s at 4 updates a frame.
    const auto fresh = After(waiting, 100, 50, 2150);
    home.captured = fresh;
    home.Emit(source, {waiting.next, Steps(900, 50)});
    Frames(kAnswer);
    ReleaseFiles();
    CHECK(away.idleRefreshes == std::vector{IdleRefresh::Asked, IdleRefresh::Taken});
    CHECK(away.restores == std::vector{fresh});
    CHECK(away.steps.empty());
}

TEST_CASE_METHOD(WaitingIdle, "A waiting idle's queued event, knock or get-up plays in order",
                 "[animation][clip-lifetime][stale-idle][req:features/animation:R3]")
{
    away.eventNames = {{40, GraphEvent::Ragdoll}, {41, GraphEvent::GetUpBegin}};
    const uint16_t event = GENERATE(uint16_t{14}, uint16_t{40}, uint16_t{41});
    auto inputs = Steps(900, 50);
    inputs.insert(inputs.begin() + 20, Event(event));
    home.captured = After(waiting, 101, 50, 2150);
    home.Emit(source, {waiting.next, inputs});
    Frames(kAnswer);
    ReleaseFiles();
    CHECK(away.idleRefreshes.empty());
    CHECK(away.restores == std::vector{waiting});
    CHECK(away.steps.size() == 50);
    REQUIRE(away.events.size() == 1);
    CHECK(away.events.front().first == event);
}

TEST_CASE_METHOD(WaitingIdle, "An event that arrives while the copy asks again keeps the waiting idle's order",
                 "[animation][clip-lifetime][stale-idle][req:features/animation:R3]")
{
    home.captured.reset();
    home.Emit(source, {waiting.next, Steps(900, 50)});
    Frames(kAnswer);
    REQUIRE(away.idleRefreshes == std::vector{IdleRefresh::Asked});
    // The owner's answer comes after its next event.
    const auto later = After(waiting, 100, 50, 2150);
    home.Emit(source, {later.next, {Event(14), StepAt(2175)}});
    Frames(2);
    const bool gap = GENERATE(false, true);
    // One operation ahead of the queue is a gap: the ordinary rule restores the owner's point instead.
    const auto answer = After(waiting, gap ? 103 : 102, 51, 2175);
    home.Emit(source, answer);
    Frames(2);
    ReleaseFiles();
    if (gap)
    {
        CHECK(away.idleRefreshes == std::vector{IdleRefresh::Asked, IdleRefresh::Recovered});
        CHECK(away.restores == std::vector{answer});
        CHECK(away.events.empty());
        return;
    }
    CHECK(away.idleRefreshes == std::vector{IdleRefresh::Asked, IdleRefresh::Refused});
    CHECK(away.restores == std::vector{waiting});
    CHECK(away.steps.size() == 51);
    REQUIRE(away.events.size() == 1);
    CHECK(away.events.front().first == 14);
}

TEST_CASE_METHOD(WaitingIdle, "A copy that asked for one waiting idle takes no unasked point for the next",
                 "[animation][clip-lifetime][stale-idle][req:features/animation:R3]")
{
    home.captured.reset();
    home.Emit(source, {waiting.next, Steps(900, 50)});
    Frames(kAnswer);
    // A newer point of the same idle arrives one operation ahead, and its own files wait.
    const auto next = After(waiting, 101, 50, 2150);
    home.Emit(source, next);
    Frames(2);
    REQUIRE(away.idleRefreshes == std::vector{IdleRefresh::Asked, IdleRefresh::Taken});
    home.Emit(source, {next.next, Steps(2150, 10)});
    Frames(2);
    // Under a second behind it, another point of the same idle is not asked for.
    home.Emit(source, After(next, 20, 10, 2400));
    Frames(2);
    ReleaseFiles();
    CHECK(away.idleRefreshes == std::vector{IdleRefresh::Asked, IdleRefresh::Taken});
    CHECK(away.restores == std::vector{next});
    CHECK(away.steps.size() == 10);
}

TEST_CASE_METHOD(WaitingIdle, "A waiting idle's queued clip change or another answered idle plays in order",
                 "[animation][clip-lifetime][stale-idle][req:features/animation:R3]")
{
    auto inputs = Steps(900, 50);
    const bool load = GENERATE(true, false);
    auto fresh = After(waiting, 100, 50, 2150);
    if (load)
    {
        GraphInput change{GraphOperation::Load};
        change.clip = {3, "ChairExit"};
        inputs.insert(inputs.begin() + 20, change);
        fresh = After(waiting, 101, 50, 2150);
    }
    else
        fresh.clips = {{3, "ChairExit"}};
    home.captured = fresh;
    home.Emit(source, {waiting.next, inputs});
    Frames(kAnswer);
    ReleaseFiles();
    // Only the answer with another idle was asked for.
    const auto expected = load ? std::vector<IdleRefresh>{} : std::vector{IdleRefresh::Asked, IdleRefresh::Refused};
    CHECK(away.idleRefreshes == expected);
    CHECK(away.restores == std::vector{waiting});
    CHECK(away.steps.size() == 50);
}

TEST_CASE_METHOD(WaitingIdle, "Under a second behind a waiting idle the copy plays every step in order",
                 "[animation][clip-lifetime][stale-idle][req:features/animation:R3]")
{
    home.captured = After(waiting, 60, 30, 1650);
    home.Emit(source, {waiting.next, Steps(900, 30)});
    Frames(kAnswer);
    ReleaseFiles();
    CHECK(away.restores == std::vector{waiting});
    CHECK(away.steps.size() == 30);
}

TEST_CASE_METHOD(PlaybackGames, "A shown copy over a second behind with its files catches up in order",
                 "[animation][clip-lifetime][stale-idle][req:features/animation:R3]")
{
    const auto point = Loop();
    Point(point);
    REQUIRE(away.restores.size() == 1);
    home.captured = After(point, 100, 50, 2150);
    home.Emit(source, {point.next, Steps(900, 50)});
    PlayFor(1500);
    CHECK(away.restores == std::vector{point});
    CHECK(away.steps.size() == 50);
}
