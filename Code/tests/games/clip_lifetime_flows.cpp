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

TEST_CASE_METHOD(PlaybackGames, "A stale file result cannot bind to a rebuilt graph at the same form",
                 "[animation][clip-lifetime][req:features/animation:E6][lifetime]")
{
    Point(Idle(1, "Lift"));
    REQUIRE(away.jobs.size() == 1);
    const auto old = awayActors.actors.at(guard.actor).key;
    awayActors.Rebuild(guard.actor);
    guest.Actors().Changed(old);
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
            game.Update();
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
