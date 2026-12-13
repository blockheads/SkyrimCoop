#include <Messages/BodyMessages.h>
#include <cmath>
#include <fake/BodyGames.h>
#include <physics/rules/Observe.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(BodyGames, "A knock, a capsule bump and a swing carry the writer's turn and slide to both viewers",
                 "[physics][mover][req:features/physics:R1][req:general/close-enough:R1]")
{
    const int kind = GENERATE(0, 1, 2);
    JoinObserver();
    Frame(6);
    auto& source = kind == 0 ? home : away;
    auto& other = kind == 0 ? away : home;
    auto& pushed = source.native.At();
    pushed.touched = kind == 2 || (kind == 1 && CapsulePush(false, true, false, false) == PushStep::Touch);
    auto& part = pushed.sample.parts.front();
    part.linear.x = 160;
    for (int i = 1; i <= 25; ++i)
    {
        source.native.Move(bucket, 5.f * static_cast<float>(i));
        if (i == 6)
            part.rotation = {0, 0, 1, 0};
        Frame();
        if (i > 9)
            for (auto* viewer : {&other, &observer})
            {
                const auto x = viewer->native.At().sample.parts.front().position.x;
                CHECK(viewer->Track().writer == source.player);
                CHECK(x > 0);
                CHECK(x <= part.position.x);
                CHECK_FALSE(viewer->native.At().held);
            }
    }
    part.linear = {};
    pushed.awake = false;
    Frame(48);
    for (auto* viewer : {&other, &observer})
    {
        const auto& final = viewer->native.At().sample.parts.front();
        CHECK(final.position.x == Approx(125).margin(0.01));
        CHECK(final.rotation == part.rotation);
        CHECK_FALSE(viewer->native.At().awake);
        CHECK(viewer->native.Count(BodyWrite::Steer) > 0);
        CHECK(std::ranges::none_of(viewer->native.writes, [](const auto& c) { return c.id == saucer; }));
    }
    CHECK(source.native.Count(BodyWrite::Steer) == 0);
    CHECK(source.native.Count(BodyWrite::Place) == 0);
}

TEST_CASE_METHOD(BodyGames, "A short push cannot throw the observer past the floor contact",
                 "[physics][mover][req:features/physics:R1][req:features/physics:E5]")
{
    home.native.Add(bucket, 200).changed = true;
    Frame(2);
    REQUIRE(away.native.Count(BodyWrite::Place) == 1);
    CHECK(away.native.At().awake);
    CHECK(away.native.Count(BodyWrite::Sleep) == 0);
    Frame(6);
    REQUIRE_FALSE(away.native.At().awake);
    REQUIRE(away.native.Count(BodyWrite::Sleep) == 1);
    auto& seen = away.native.At();
    seen.touched = true;
    seen.sample.parts[0].linear.x = 160;
    away.native.Move(bucket, 205);
    Frame();
    away.native.Move(bucket, 210);
    Frame();
    away.native.Move(bucket, 215);
    seen.sample.parts[0].linear = {};
    for (int i = 0; i < 50; ++i)
    {
        Frame();
        const auto& body = home.native.At().sample.parts.front();
        CHECK(body.position.x < 216);
        CHECK(body.position.z == 0);
    }
    CHECK(home.native.At().sample.parts.front().position.x == Approx(215).margin(0.5));
    CHECK(home.native.Count(BodyWrite::Steer) > 0);
    for (const auto& write : home.native.writes)
        if (write.write == BodyWrite::Steer)
        {
            CHECK(std::abs(write.parts[0].linear.x) <= 240.f);
            CHECK(write.parts[0].linear.z == 0);
        }
    CHECK(away.native.Count(BodyWrite::Place) == 1);
}

TEST_CASE_METHOD(BodyGames, "A flying bucket crosses equal solver steps despite late and early network timestamps",
                 "[physics][copy-clock][req:features/physics:R1]")
{
    away.native.seconds = 1.f / 60;
    home.native.At().sample.parts.front().linear.x = 300;
    const auto start = now;
    for (int i = 0; i < 90; ++i)
    {
        now = start + (1000 * i + 30) / 60 + (i % 2 ? 11 : 0);
        home.native.Move(bucket, 5.f * static_cast<float>(i));
        const auto before = away.native.At().sample.parts.front().position.x;
        Frame();
        if (i >= 16)
        {
            const auto step = away.native.At().sample.parts.front().position.x - before;
            CHECK(std::abs(step - 5.f) < 5.f / 3);
        }
    }
    CHECK(away.native.Count(BodyWrite::Place) == 0);
}

TEST_CASE_METHOD(BodyGames, "An idle wake leaves the bottle free to grab, and a busy island permits another push",
                 "[physics][woken-still][req:features/physics:E2][req:features/physics:E1]")
{
    for (int i = 0; i < 50; ++i)
    {
        home.native.At().changed = home.native.At().awake = true;
        Frame();
    }
    REQUIRE_FALSE(away.game.Physics().Current(bucket));
    CHECK(away.native.writes.empty());
    SECTION("An idle bottle can still be held")
    {
        away.items.positions[bucket.subject] = {bucket.subject, {}, 0, 16};
        REQUIRE(away.items.TryGrab(bucket.subject));
        Frame(9);
        CHECK(away.items.held == bucket.subject);
        CHECK(away.items.releases == 0);
        CHECK(home.items.supported.contains(bucket.subject));
    }
    SECTION("The bucket rests while the island stays awake and can move again without a wake event")
    {
        home.native.neighborMoving = true;
        away.native.neighborMoving = GENERATE(false, true);
        home.native.Move(bucket, 30);
        Frame(117);
        REQUIRE(away.Track().resting);
        CHECK(away.native.At().sample.parts.front().position.x == Approx(30).margin(0.01));
        CHECK(away.native.At().awake == away.native.neighborMoving);
        CHECK(home.native.At().awake);
        CHECK_FALSE(host.Physics().Current(bucket));
        home.native.Move(bucket, 45);
        home.native.At().changed = false;
        Frame(7);
        CHECK_FALSE(away.Track().resting);
        Frame(42);
        CHECK(away.Track().resting);
        CHECK(away.native.At().sample.parts.front().position.x == Approx(45).margin(0.01));
        away.native.At().touched = true;
        away.native.Move(bucket, 52);
        Frame(8);
        CHECK(home.Track().writer == ben);
    }
}

TEST_CASE_METHOD(BodyGames, "A pending rest waits through missing 3D and locked reads unless a newer flight replaces it",
                 "[physics][deferred-rest][req:features/physics:R1]")
{
    const bool missing = GENERATE(false, true);
    if (missing)
        away.native.unloaded.insert(bucket);
    else
        away.native.blocked = true;
    home.native.At().touched = true;
    home.native.Move(bucket, 191);
    Frame(7);
    home.native.Move(bucket, 212);
    Frame(45);
    REQUIRE(away.Track().resting);
    CHECK(away.native.reads[bucket] == 0);
    CHECK(away.native.writes.empty());
    CHECK(away.native.At().sample.parts.front().position.x == 0);
    SECTION("Apply once there is a model")
    {
        away.native.unloaded.clear();
        away.native.blocked = false;
        Frame(37);
        CHECK(away.native.At().sample.parts.front().position.x == 212);
        CHECK(away.native.Count(BodyWrite::Place) == 1);
        CHECK_FALSE(away.native.At().awake);
    }
    SECTION("Replace the pending pose")
    {
        home.native.At().touched = true;
        home.native.Move(bucket, 332);
        Frame(5);
        away.native.unloaded.clear();
        away.native.blocked = false;
        Frame(8);
        CHECK_FALSE(away.Track().resting);
        CHECK(away.native.At().sample.parts.front().position.x == 332);
        CHECK(away.native.Count(BodyWrite::Steer) > 0);
        CHECK(away.native.Count(BodyWrite::Sleep) == 0);
        CHECK(away.native.Count(BodyWrite::Place) == 1);
    }
}

TEST_CASE_METHOD(BodyGames, "Each viewer hears nearby clutter in motion and the final rest even from far away",
                 "[physics][stream][req:features/physics:R1][req:general/close-enough:R1]")
{
    JoinObserver();
    Frame(6);
    away.game.Actors().Report(Dressed(second));
    observer.game.Actors().Report(Dressed(third));
    Frame(6);
    away.game.Movement().Change({MotionChange::Start, {second, {}, now, {hall, 0}}});
    observer.game.Movement().Change({MotionChange::Start, {third, {}, now, {hall, 20000}}});
    Frame(7);
    REQUIRE(host.Movement().Current(second.actor));
    REQUIRE(host.Movement().Current(third.actor));
    home.native.At().touched = home.native.At(saucer).touched = true;
    home.native.Move(bucket, 100);
    home.native.Move(saucer, 19900);
    Frame(8);
    const auto distant = observer.Track().latest;
    const auto other = away.Track(saucer).latest;
    home.native.Move(bucket, 170);
    home.native.Move(saucer, 19980);
    Frame(10);
    CHECK(away.Track().latest.parts.front().position.x == 170);
    CHECK(observer.Track(saucer).latest.parts.front().position.x == 19980);
    CHECK(observer.Track().latest == distant);
    CHECK(away.Track(saucer).latest == other);
    Frame(42);
    for (auto* viewer : {&away, &observer})
    {
        REQUIRE(viewer->Track().resting);
        REQUIRE(viewer->Track(saucer).resting);
        CHECK(viewer->native.At().sample.parts.front().position.x == Approx(170).margin(0.5));
        CHECK(viewer->native.At(saucer).sample.parts.front().position.x == Approx(19980).margin(0.5));
    }
}

TEST_CASE_METHOD(BodyGames, "Loose motion crosses an exterior border while an indoor viewer gets the exact rest",
                 "[physics][stream][req:features/physics:R1][req:general/close-enough:R1]")
{
    JoinObserver();
    Frame(6);
    away.game.Actors().Report(Dressed(second));
    observer.game.Actors().Report(Dressed(third));
    Frame(6);
    constexpr SubjectId shop{0x148a};
    const auto neighbor = GENERATE(SubjectId{0x6677}, GeneratedCell(0x3c, 1, 0));
    home.native.exteriors[hall] = 0x3c;
    home.native.exteriors[SubjectId{0x6677}] = 0x3c;
    away.game.Movement().Change({MotionChange::Start, {second, {}, now, {shop, 4100}}});
    observer.game.Movement().Change({MotionChange::Start, {third, {}, now, {neighbor, 4100}}});
    Frame(4);
    REQUIRE(host.Movement().Current(second.actor));
    REQUIRE(host.Movement().Current(third.actor));

    home.native.At().touched = true;
    home.native.Move(bucket, 4000);
    Frame(5);
    REQUIRE(away.Track().latest.parts.front().position.x == 4000);
    REQUIRE(observer.Track().latest.parts.front().position.x == 4000);
    constexpr float end = 4095.071f;
    home.native.Move(bucket, end);
    Frame(6);
    CHECK(away.Track().latest.parts.front().position.x == 4000);
    CHECK(observer.Track().latest.parts.front().position.x == Approx(end).margin(1.f / 64));
    CHECK_FALSE(observer.Track().resting);
    Frame(40);
    for (const auto* game : {&away, &observer})
    {
        const auto state = game->Track();
        CHECK(state.resting);
        CHECK(state.latest.parts.front().position.x == end);
        CHECK(state.latest.parts.front().rotation == BodyRotation{});
    }
}
