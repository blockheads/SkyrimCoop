#include <fake/BodyGames.h>
#include <physics/BodyGroupTypes.h>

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
