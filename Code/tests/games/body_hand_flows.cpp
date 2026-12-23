#include <fake/BodyGames.h>
#include <join/Images.h>
#include <physics/rules/Observe.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(BodyGames, "A sleeping hold excludes both other hands until the first free fall",
                 "[physics][held-knock-rest][req:features/physics:E1][req:features/physics:R2]"
                 "[req:general/own-game-first:R4]")
{
    JoinObserver();
    Frame(5);
    auto& holder = GENERATE(false, true) ? home : away;
    auto& other = holder.player == ana ? away : home;
    const auto id = bucket.subject;
    auto& hands = holder.items;
    hands.positions[id] = {id, {}, 0, 16, 0, 90};
    REQUIRE(hands.TryGrab(id));
    holder.native.At().held = true;
    Frame(12);
    for (auto* viewer : {&other, &observer})
    {
        REQUIRE(viewer->items.supported.contains(id));
        REQUIRE(viewer->items.TryGrab(id)); // Skyrim made springs before the next serial update.
        viewer->native.At().touched = true;
    }
    Frame(100);
    for (auto* viewer : {&other, &observer})
    {
        CHECK_FALSE(viewer->items.held);
        CHECK(viewer->items.releases == 1);
        CHECK(viewer->items.bag[plainMug] == 0);
        CHECK(viewer->items.supported.contains(id));
        CHECK(viewer->native.At().sample.parts.front().position.z == 90);
        CHECK_FALSE(viewer->game.Physics().Current(bucket));
    }
    REQUIRE(hands.held == id);
    const auto* carried = host.HostItems()->Object(id);
    REQUIRE(carried);
    REQUIRE(carried->grip);
    CHECK(carried->grip->writer == holder.player);
    holder.native.At().sample.parts.front().position.z = 90;
    holder.native.At().held = false;
    hands.held.reset();
    Frame(8);
    REQUIRE_FALSE(holder.Track().resting);
    REQUIRE(holder.Track().writer == holder.player);
    holder.native.At().sample.parts.front().position.z = 15;
    holder.native.Move(bucket, 90);
    Frame(14);
    CHECK_FALSE(other.Track().resting);
    Frame(36);
    for (auto* viewer : {&other, &observer})
    {
        CHECK_FALSE(viewer->items.supported.contains(id));
        CHECK(viewer->native.At().sample.parts.front().position.z == Approx(15).margin(0.01));
        CHECK(viewer->native.At().sample.parts.front().position.x == Approx(90).margin(0.01));
        CHECK_FALSE(viewer->native.At().held);
    }
    CHECK(holder.native.Count(BodyWrite::Steer) == 0);
    CHECK(holder.native.Count(BodyWrite::Place) == 0);
    Frame(5);
    REQUIRE(home.files.Write(host.SavePoint()));
    const auto saved = ReadRecords(home.files.saved);
    REQUIRE(saved);
    REQUIRE(saved->inventory.objects.size() == 1);
    CHECK(saved->inventory.objects.front().pose.tick == 0);

    const auto rest = other.native.At().sample.parts.front().position;
    other.items.positions[id] = {id, {}, 0, rest.x, rest.y, rest.z};
    REQUIRE(other.items.TryGrab(id));
    other.native.At().held = true;
    Frame(8);
    const auto* reclaimed = host.HostItems()->Object(id);
    REQUIRE(reclaimed);
    REQUIRE(reclaimed->grip);
    CHECK(reclaimed->grip->writer == other.player);
    CHECK(other.items.held == id);
    CHECK(hands.supported.contains(id));
}

TEST_CASE_METHOD(BodyGames, "A carrier that leaves or falls silent releases the last confirmed hold",
                 "[physics][held-knock-rest][req:features/physics:R1]")
{
    const auto id = bucket.subject;
    away.items.positions[id] = {id, {}, 0, 65, 0, 30};
    REQUIRE(away.items.TryGrab(id));
    Frame(14);
    REQUIRE(home.items.supported.contains(id));
    const auto grip = host.HostItems()->Object(id)->grip;
    REQUIRE(grip);
    left = true;
    SECTION("Disconnect")
    {
        host.Leave(ben);
    }
    SECTION("The holder stops supplying refreshes")
    {
        away.items.positions[id].x = 350; // Never reached the host.
        Frame(40);
        CHECK(home.items.supported.contains(id));
        Frame(30);
        left = false;
    }
    Frame(8);
    CHECK_FALSE(home.items.supported.contains(id));
    CHECK_FALSE(host.HostItems()->Object(id)->grip);
    CHECK(home.items.positions.at(id).x == 65);
    CHECK(host.HostItems()->Object(id)->pose.action != grip->action);
    if (!left)
    {
        CHECK_FALSE(away.items.held);
        CHECK(away.items.positions.at(id).x == 65);
        CHECK_FALSE(away.items.supported.contains(id));
    }
    REQUIRE(home.items.TryGrab(id));
    Frame(6);
    CHECK(home.items.held == id);
}

TEST_CASE_METHOD(BodyGames, "A controller on a copy stops a plate in the local hand and passes unclaimed clutter",
                 "[physics][copy-step][req:features/movement:R2][req:features/physics:E6]")
{
    JoinObserver();
    host.Actors().Report(Dressed(guard));
    Frame(8);
    REQUIRE(away.actors.actors.contains(guard.actor));
    const auto id = bucket.subject;
    REQUIRE(away.items.TryGrab(id));
    auto& plate = away.native.At();
    plate.held = true;
    Frame(7);
    const auto side = GENERATE(false, true);
    for (int i = 0; i < 20; ++i)
    {
        // The fake manifold supplies the displacement 62648 asks 79133 to keep.
        const float inward = 165.f - static_cast<float>(i) * 4;
        const float stop = side ? 120.f : 128.f;
        const auto step = CapsulePush(true, false, plate.held, false);
        const float x = step == PushStep::Native ? std::max(inward, stop) : inward;
        away.items.positions[id] = {id, {}, 0, side ? x : 0, 0, side ? 0 : x};
        Frame();
        for (const auto* viewer : {&home, &observer})
            if (viewer->items.positions.contains(id))
            {
                const auto& shown = viewer->items.positions.at(id);
                CHECK((side ? shown.x : shown.z) >= stop);
            }
    }
    Frame(6);
    CHECK(home.items.positions.at(id).x == (side ? 120 : 0));
    CHECK(observer.items.positions.at(id).z == (side ? 0 : 128));
    if (CapsulePush(true, false, false, false) != PushStep::Ignore)
        home.native.Move(saucer, 40);
    Frame(9);
    CHECK_FALSE(away.game.Physics().Current(saucer));
    CHECK(home.native.At(saucer).sample.parts.front().position.x == 0);
}

TEST_CASE("A standing guest's copy takes its owner's height on a floor and its own on a slope",
          "[physics][copy-step][req:features/movement:E3][req:features/movement:E9]")
{
    BodyGames games(true);
    auto& guest = games.away.game;
    auto& playback = games.home.playback;
    playback.frameSeconds = 1.f / 60;
    guest.Actors().Report(Dressed(second));
    games.Frame(6);
    guest.Movement().Change({MotionChange::Start, {second, {}, games.now, {hall, 20, 10, 272.6f}}});
    games.Frame(8);
    const auto* motion = guest.Movement().Current(second.actor);
    REQUIRE(motion);
    auto rest = motion->latest;
    rest.tick = games.now;
    guest.Movement().Change({MotionChange::Rest, rest});
    games.Frame(8);
    REQUIRE(playback.targets.contains(second.actor));
    const auto& shown = playback.positions.at(second.actor);
    SECTION("Its controller rests half a unit lower on the same floor")
    {
        playback.floor[second.actor] = 272.07f;
        for (int i = 0; i < 4; ++i)
        {
            games.Frame();
            CHECK(shown.z == Approx(272.6f));
        }
        playback.floor[second.actor] = 260;
        games.Frame();
        CHECK(shown.z == 260);
    }
    SECTION("Its controller rests lower and nobody looks at it")
    {
        playback.floor[second.actor] = 270.85f;
        playback.outOfView.insert(second.actor);
        for (int i = 0; i < 4; ++i)
        {
            games.Frame();
            CHECK(shown.z == Approx(272.6f));
        }
        playback.outOfView.clear();
        games.Frame();
        CHECK(shown.z == Approx(272.6f));
    }
    SECTION("The owner is in first person on a bank, where no body of its own is lowered")
    {
        for (int i = 0; i < 60; ++i)
        {
            playback.footPlacement[second.actor] = shown.z + (250.6f - shown.z) * 0.16f;
            games.Frame();
        }
        CHECK(shown.z == Approx(250.6f).margin(0.1));
    }
    SECTION("Nobody looks at it on a bank until later")
    {
        // The owner in first person stands at its controller's height, any other owner with its feet on the ground.
        const bool firstPerson = GENERATE(true, false);
        const float controller = firstPerson ? 270.85f : 292.f;
        const float ground = firstPerson ? 250.6f : 272.6f;
        playback.floor[second.actor] = controller;
        playback.outOfView.insert(second.actor);
        for (int i = 0; i < 4; ++i)
        {
            games.Frame();
            CHECK(shown.z == Approx(firstPerson ? 272.6f : controller));
        }
        playback.outOfView.clear();
        for (int i = 0; i < 60; ++i)
        {
            playback.footPlacement[second.actor] = shown.z + (ground - shown.z) * 0.16f;
            games.Frame();
        }
        CHECK(shown.z == Approx(ground).margin(0.1));
    }
}
