#include <fake/BodyGames.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(BodyGames, "A small host knock repairs only a left-behind node, including a turn in place",
                 "[physics][body-scene-phase][req:features/physics:E12]")
{
    const int lag = GENERATE(0, 1, 2);
    checkPhase = true;
    auto& seen = home.native.At();
    seen.touched = true;
    Frame(5);
    home.native.Move(bucket, lag == 2 ? 0 : 9);
    if (lag == 2)
        seen.sample.parts[0].rotation = {0, 0, 1, 0};
    seen.nodeBehind = lag != 0;
    Frame(3);
    seen.awake = false;
    Frame(46);
    REQUIRE(away.Track().resting);
    CHECK(away.Track().latest.parts == seen.sample.parts);
    CHECK(std::ranges::count(home.native.writes, true, &BodyCommand::followNode) == (lag ? 1 : 0));
    if (lag)
    {
        REQUIRE(home.native.nodes.contains(bucket));
        const auto& node = home.native.nodes.at(bucket);
        CHECK(node.position == seen.sample.parts.front().position);
        CHECK(node.rotation == seen.sample.parts.front().rotation);
    }
    CHECK(home.native.Count(BodyWrite::Place) == 0);
    CHECK(home.native.Count(BodyWrite::Steer) == 0);
}

TEST_CASE_METHOD(BodyGames, "Held poses, their release and the next rest reach the scene only between frames",
                 "[physics][body-scene-phase][req:features/physics:R1][req:features/physics:E12]")
{
    checkPhase = true;
    const auto id = bucket.subject;
    REQUIRE(away.items.TryGrab(id));
    away.native.At().held = true;
    away.items.positions[id] = {id, {}, 0, 25, 0, 100};
    Frame(10);
    REQUIRE(home.items.supported.contains(id));
    CHECK(home.items.positions.at(id).x == 25);
    away.items.positions.at(id).x = 84;
    Frame(8);
    CHECK(home.items.positions.at(id).x == 84);
    CHECK(home.native.At().sample.parts.front().position.z == 100);
    away.items.held.reset();
    away.native.At().held = false;
    away.native.Move(bucket, 92);
    Frame(6);
    REQUIRE_FALSE(home.items.supported.contains(id));
    dropMotion = true;
    away.native.Move(bucket, 306);
    away.native.At().nodeBehind = true;
    Frame(48);
    CHECK(away.native.nodes.at(bucket).position.x == 306);
    CHECK(home.native.nodes.at(bucket).position.x == 306);
    CHECK_FALSE(home.native.At().awake);
    CHECK(away.native.Count(BodyWrite::Place) == 0);
}

TEST_CASE_METHOD(BodyGames, "A body grant cancels an unloaded hand placement before the reference appears",
                 "[physics][held-knock-rest][req:features/physics:R1]")
{
    JoinObserver();
    Frame(6);
    const auto id = bucket.subject;
    observer.items.objects.erase(id);
    observer.native.unloaded.insert(bucket);
    REQUIRE(away.items.TryGrab(id));
    away.items.positions[id] = {id, {}, 0, 11, 0, 80};
    away.native.At().held = true;
    Frame(12);
    REQUIRE(observer.items.placementAttempts > 0);
    away.native.At().held = false;
    away.items.held.reset();
    away.native.Move(bucket, 90);
    Frame(7);
    away.native.Move(bucket, 156);
    Frame(43);
    REQUIRE(observer.Track().resting);
    observer.items.objects[id] = true;
    observer.game.Items().Appeared(world, id);
    observer.native.unloaded.clear();
    Frame(38);
    CHECK(observer.items.placements == 0);
    CHECK_FALSE(observer.items.supported.contains(id));
    CHECK(observer.native.At().sample.parts.front().position.x == 156);
}

TEST_CASE_METHOD(BodyGames, "A simulated prop ignores reference move rows during a push, at rest and on a script move",
                 "[physics][world-rest-phase][req:features/physics:R1][req:features/physics:E12]")
{
    checkPhase = true;
    constexpr auto form = static_cast<uint32_t>(saucer.subject);
    auto& ref = home.objects.Put(form, ObjectKind::Other);
    auto& copy = away.objects.Put(form, ObjectKind::Other);
    const auto row = [&](float x) {
        ref.state.pose.position[0] = x;
        host.Objects().Inputs()->Changed(form, ObjectMove);
    };
    CHECK_FALSE(ChangedFields(4) & ObjectMove);
    away.native.At(saucer).touched = true;
    away.native.Move(saucer, 24);
    Frame(8);
    REQUIRE(home.Track(saucer).writer == ben);
    row(10);
    away.native.Move(saucer, 48);
    Frame(9);
    CHECK(away.objects.edits == 0);
    CHECK(away.native.At(saucer).sample.parts.front().position.x == 48);
    Frame(40);
    REQUIRE(away.Track(saucer).resting);
    row(49);
    Frame(8);
    CHECK(away.objects.edits == 0);
    CHECK(away.native.At(saucer).sample.parts.front().position.x == 48);
    ref.state.scale = 125;
    row(200);
    host.Objects().Inputs()->Changed(form, ObjectScale);
    home.native.Move(saucer, 300);
    home.native.At(saucer).placed = true;
    Frame(12);
    CHECK(copy.state.scale == 125);
    CHECK(copy.state.pose.position[0] == 0);
    CHECK(away.native.nodes.at(saucer).position.x == 300);
    CHECK_FALSE(away.native.At(saucer).awake);
    CHECK(away.native.Count(BodyWrite::Place) == 1);

    // A keyframed reference still relies on its ordinary move record.
    home.native.keyframed.insert(saucer);
    row(355);
    Frame(6);
    CHECK(copy.state.pose.position[0] == 355);
}
