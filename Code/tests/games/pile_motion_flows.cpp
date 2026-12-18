#include <cmath>
#include <fake/BodyGames.h>
#include <physics/BodyGroupTypes.h>
#include <physics/rules/Playback.h>
#include <physics/rules/Watch.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(BodyGames, "A touching pile waits for the last moving piece while a separate cup rests",
                 "[physics][pile][req:features/physics:E1][req:general/close-enough:R6]")
{
    const BodyId mug{SubjectId{0x1265}};
    home.native.Add(mug);
    away.native.Add(mug);
    for (const auto id : {bucket, saucer, mug})
    {
        away.native.At(id).touched = true;
        away.native.Move(id, 22);
    }
    away.native.At(bucket).contacts = {saucer};
    Frame(6);
    for (int i = 0; i < 45; ++i)
    {
        away.native.Move(bucket, 25.f + 3.f * static_cast<float>(i));
        Frame();
    }
    REQUIRE(away.Track(mug).resting);
    REQUIRE_FALSE(away.Track(bucket).resting);
    CHECK_FALSE(away.Track(saucer).resting);
    CHECK(home.Track(saucer).writer == ben);
    for (int i = 0; i < 38; ++i)
    {
        Frame();
        REQUIRE(away.Track(bucket).resting == away.Track(saucer).resting);
    }
    CHECK(away.Track(bucket).resting);
    Frame(12);
    for (const auto id : {bucket, saucer})
    {
        CHECK(home.native.At(id).sample.parts.front().position.x ==
              Approx(away.native.At(id).sample.parts.front().position.x).margin(0.5));
        CHECK_FALSE(home.native.At(id).awake);
    }
}

TEST_CASE_METHOD(BodyGames, "A slight capsule push remains the guest's while it leans and refreshes the claim",
                 "[physics][mover][req:features/physics:E6][req:features/physics:R1]")
{
    away.native.At().touched = true;
    away.native.Move(bucket, 1.6f);
    for (int i = 0; i < 125; ++i)
    {
        away.native.At().touched = true;
        Frame();
        if (i > 4)
        {
            CHECK(home.Track().writer == ben);
            REQUIRE_FALSE(away.Track().resting);
        }
    }
    Frame(27);
    CHECK(away.Track().resting);
    CHECK(away.native.Count(BodyWrite::Place) == 0);
    CHECK(away.native.At().sample.parts.front().position.x == Approx(1.6f));
    CHECK(home.native.At().sample.parts.front().position.x == Approx(1.6f).margin(0.01));
}

TEST_CASE_METHOD(BodyGames, "A released bucket shifts a resting plate before or after the next read",
                 "[physics][pile][held-knock-rest][req:features/physics:E1][req:features/physics:R1]")
{
    home.native.Add(saucer, 8).changed = true;
    Frame(11);
    REQUIRE(away.Track(saucer).resting);
    REQUIRE(away.items.TryGrab(bucket.subject));
    away.items.positions[bucket.subject] = {bucket.subject, {}, 0, 2, 0, 90};
    away.native.At().held = true;
    Frame(8);
    away.native.writes.clear();
    away.items.held.reset();
    away.native.At().held = false;
    away.native.Move(bucket, 4);
    if (GENERATE(false, true))
        Frame(7);
    auto& plate = away.native.At(saucer);
    plate.contacts = {bucket};
    away.native.Move(saucer, 9.5f);
    Frame(10);
    REQUIRE(home.Track(saucer).writer == ben);
    REQUIRE(home.Track(saucer).latest.parts.front().position.x == 9.5f);
    SECTION("The hand's pile comes to rest where it landed")
    {
        Frame(45);
        CHECK(away.Track(saucer).resting);
        CHECK(plate.sample.parts.front().position.x == Approx(9.5f));
        CHECK(home.native.At(saucer).sample.parts.front().position.x == Approx(9.5f).margin(0.01));
        CHECK(away.native.Count(BodyWrite::Place) == 0);
    }
    SECTION("A direct host touch takes only the plate")
    {
        home.native.At(saucer).touched = true;
        home.native.Move(saucer, 41);
        Frame(6);
        CHECK(away.Track(saucer).writer == ana);
        CHECK(away.Track().writer == ben);
        Frame(45);
        CHECK(plate.sample.parts.front().position.x == Approx(41).margin(0.5));
    }
}

TEST_CASE_METHOD(BodyGames, "A played bucket passes an untouched plate and returns its original group at rest",
                 "[physics][pile][req:features/physics:E5]")
{
    using namespace BodyGroups;
    away.native.At().touched = true;
    away.native.Move(bucket, 25);
    Frame(6);
    REQUIRE(home.native.groups.at(bucket) == BodyGroup::Played);
    REQUIRE(away.native.groups.at(bucket) == BodyGroup::Moving);
    if (Decide((uint32_t{kPlayed} << 16) | 4, 4) != Meet::kPass)
        home.native.Move(saucer, 16);
    Frame(45);
    for (auto* side : {&home, &away})
    {
        CHECK(side->native.At(saucer).sample.parts.front().position.x == 0);
        CHECK_FALSE(side->game.Physics().Current(saucer));
        CHECK_FALSE(side->native.groups.contains(bucket));
    }
}

TEST_CASE_METHOD(BodyGames, "A bumped bucket passes its motion to a plate and the writer receives no correction",
                 "[physics][mover][req:features/physics:R1]")
{
    away.native.At().touched = true;
    away.native.Move(bucket, 14);
    Frame(8);
    auto& plate = away.native.At(saucer);
    plate.contacts = {bucket};
    away.native.Move(saucer, 21);
    plate.sample.parts[0].linear.x = 20;
    Frame(7);
    REQUIRE(home.Track(saucer).writer == ben);
    plate.sample.parts[0].linear.x = 0;
    away.native.Move(saucer, 72);
    Frame(45);
    REQUIRE(away.Track(saucer).resting);
    CHECK(home.native.At(saucer).sample.parts.front().position.x == Approx(72).margin(0.01));
    CHECK(away.native.Count(BodyWrite::Steer) == 0);
    CHECK(away.native.Count(BodyWrite::Place) == 0);
}

TEST_CASE_METHOD(BodyGames, "A jointed container's rest is placed whole and asleep instead of being steered forever",
                 "[physics][rest][req:features/physics:R1][req:general/close-enough:R1]")
{
    // MQ206's DesecratedStormCloak (CONT EBE06): an 11-part ragdoll the guest steered every frame after the rest.
    for (auto* game : {&home, &away})
        game->native.At(saucer).sample.parts.resize(3);
    away.native.jointSettle[saucer] = 0.012f;
    const auto flight = [&](float aFrom) {
        home.native.At(saucer).touched = true;
        for (int i = 1; i <= 6; ++i)
        {
            home.native.Move(saucer, aFrom + 10.f * static_cast<float>(i));
            Frame();
        }
        home.native.At(saucer).awake = false;
    };
    const auto onRest = [&] {
        const auto& rest = home.native.At(saucer).sample.parts;
        const auto& held = away.native.At(saucer).sample.parts;
        REQUIRE(held.size() == rest.size());
        for (size_t i = 0; i < rest.size(); ++i)
        {
            CHECK(held[i].position.x == Approx(rest[i].position.x).margin(2));
            const auto& a = held[i].rotation;
            const auto& b = rest[i].rotation;
            CHECK(std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w) > std::cos(0.02f / 2));
        }
    };
    const auto settled = [&] {
        const auto writes = away.native.writes.size();
        Frame(30);
        CHECK(away.native.writes.size() == writes);
    };

    SECTION("It sleeps exactly on the rest")
    {
        flight(0);
        Frame(60);
        REQUIRE(away.Track(saucer).resting);
        settled();
        CHECK_FALSE(away.native.At(saucer).awake);
        CHECK(away.native.Count(BodyWrite::PlaceAsleep) >= 1);
        onRest();
    }
    SECTION("The guest's own player standing on it refuses the sleep: placed again for 2 s, then left as it lies")
    {
        away.native.neighborMoving = true;
        flight(0);
        Frame(100);
        REQUIRE(away.Track(saucer).resting);
        settled();
        // Placed asleep each frame of the settle window only (Skyrim's window is wall time; frames here are 33 ms).
        CHECK(away.native.Count(BodyWrite::PlaceAsleep) <= kSettleMs / 33 + 2);
        away.native.neighborMoving = false;
        settled();
        onRest();
    }
    SECTION("A later flight wakes it, it follows, and the next rest places it asleep again")
    {
        flight(0);
        Frame(60);
        REQUIRE_FALSE(away.native.At(saucer).awake);
        const auto steers = away.native.Count(BodyWrite::Steer);
        flight(60);
        CHECK(away.native.Count(BodyWrite::Steer) > steers);
        Frame(60);
        REQUIRE(away.Track(saucer).resting);
        CHECK(away.Track(saucer).latest.parts.front().position.x == 120);
        settled();
        CHECK_FALSE(away.native.At(saucer).awake);
        onRest();
    }
}

TEST_CASE_METHOD(BodyGames, "Two jointed containers in one island: a place that wakes the other is repaired and ends",
                 "[physics][rest][req:features/physics:R1][req:general/close-enough:R1]")
{
    // MQ206: a new rest for 1019DE placed it against 1019A9, whose island slept with it 2.35 degrees off its rest.
    for (auto* game : {&home, &away})
        for (const auto id : {saucer, bucket})
            game->native.At(id).sample.parts.resize(3);
    away.native.islands = {{saucer, 1}, {bucket, 1}};
    const auto flight = [&](BodyId aId, float aFrom) {
        home.native.At(aId).touched = true;
        for (int i = 1; i <= 6; ++i)
        {
            home.native.Move(aId, aFrom + 10.f * static_cast<float>(i));
            Frame();
        }
        home.native.At(aId).awake = false;
        Frame(60);
        REQUIRE(away.Track(aId).resting);
    };
    const auto onRest = [&](BodyId aId) {
        const auto& rest = home.native.At(aId).sample.parts;
        const auto& held = away.native.At(aId).sample.parts;
        REQUIRE(held.size() == rest.size());
        bool on = true;
        for (size_t i = 0; i < rest.size(); ++i)
        {
            const auto& a = held[i].rotation;
            const auto& b = rest[i].rotation;
            on = on && std::abs(held[i].position.x - rest[i].position.x) <= 2 &&
                 std::abs(a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w) > std::cos(0.02f / 2);
        }
        return on;
    };
    const auto settled = [&] {
        const auto writes = away.native.writes.size();
        Frame(30);
        return away.native.writes.size() == writes;
    };
    flight(bucket, 200);
    flight(saucer, 0);
    REQUIRE(onRest(bucket));

    SECTION("The woken mate is placed back once and both end on their rests")
    {
        away.native.mateDrifts = 1;
        flight(saucer, 60);
        Frame(90);
        CHECK(settled());
        CHECK(onRest(saucer));
        CHECK(onRest(bucket));
    }
    SECTION("Each place waking the other: the chase ends at the bound, each left as it lies")
    {
        away.native.mateDrifts = -1;
        flight(saucer, 60);
        // 20 s of frames: without the bound the two would still be placing each other.
        const auto placed = away.native.Count(BodyWrite::PlaceAsleep);
        Frame(600);
        CHECK(settled());
        const uint64_t window = kSettleMs / 33 + 2;
        CHECK(away.native.Count(BodyWrite::PlaceAsleep) - placed <= 2 * (kRestRepairs + 1ull) * window);
        CHECK_FALSE(away.native.At(saucer).awake);
        CHECK_FALSE(away.native.At(bucket).awake);
    }
}
