#include <catch2/catch.hpp>
#include <cmath>
#include <inventory/rules/Objects.h>
#include <physics/rules/Authority.h>
#include <physics/rules/Observe.h>
#include <physics/rules/Playback.h>

using namespace Coop;

namespace
{
BodySample Sample(uint64_t aTick)
{
    return {{SubjectId{91}}, ActionId{4}, aTick, BodyPhase::Loose, {SubjectId{2}}, {{{0, 0, 100}}}};
}
} // namespace

TEST_CASE("Playback brackets the newest point at epoch ticks and keeps the shorter spin",
          "[physics][epoch][req:features/physics:R1]")
{
    const auto start = Sample(1797100000997);
    auto stop = start;
    stop.tick += 100;
    auto& part = stop.parts.front();
    part.position.x = 4;
    part.rotation = {0, 0, -0.6f, -0.8f};
    CHECK(BodyAt(start, stop, start.tick - 1) == start);
    CHECK(BodyAt(start, stop, start.tick + 1).parts[0].position.x == Approx(0.04));
    const auto half = BodyAt(start, stop, start.tick + 50);
    CHECK(half.parts[0].position.x == Approx(2));
    CHECK(half.parts[0].rotation.z == Approx(0.31622777));
    CHECK(BodyAt(start, stop, start.tick + 75).parts[0].position.x == Approx(3));
    CHECK(BodyAt(start, stop, stop.tick + 1) == stop);
    CHECK(BodyAt(start, stop, stop.tick + 1000) == stop);
    auto remade = stop;
    remade.parts.push_back({});
    CHECK(BodyAt(start, remade, start.tick + 50) == start);
}

TEST_CASE("A free fall follows its measured arc while a bounce and a getting-up limb stay bracketed",
          "[physics][rising][req:general/close-enough:R2]")
{
    auto from = Sample(1000);
    from.parts[0].linear = {100, 0, 200};
    auto to = from;
    to.tick += 1000;
    auto& p = to.parts.front();
    p.position = {100, 0, -43};
    p.linear.z = -486;
    p.rotation = {0, 0, 1, 0};
    const auto half = BodyAt(from, to, 1500);
    CHECK(half.parts[0].position.x == Approx(50));
    CHECK(half.parts[0].position.z == Approx(114.25));
    CHECK(half.parts[0].linear.z == Approx(-143));
    CHECK(half.parts[0].rotation.z == Approx(0.70710678));
    CHECK(BodyAt(from, to, 2050) == to);
    p.linear.z = 100;
    CHECK(BodyAt(from, to, 1500).parts[0].position.z == Approx(28.5));
    p.linear.z = -486;
    from.phase = to.phase = BodyPhase::Rising;
    from.id.life = to.id.life = LifeId{3};
    CHECK(BodyAt(from, to, 1500).parts[0].position.z == Approx(28.5));
    CHECK(BodyAt(from, to, 2050) == to);
}

TEST_CASE("A throw is sampled sparingly, a sudden bounce immediately and a still point for repair",
          "[physics][stream][req:features/physics:R1]")
{
    auto last = Sample(1000);
    last.parts.front().linear.x = 70;
    auto point = last;
    int sends{};
    for (int i = 1; i <= 60; ++i)
    {
        point.tick += 16;
        point.parts[0].position.x += 1.12f;
        if (SendBody(last, point))
        {
            last = point;
            ++sends;
        }
    }
    CHECK(sends > 2);
    CHECK(sends < 30);
    point = last;
    point.tick += 249;
    CHECK_FALSE(SendBody(last, point));
    ++point.tick;
    CHECK(SendBody(last, point));
    point.tick = last.tick + 15;
    point.parts[0].linear.x = -70;
    CHECK_FALSE(SendBody(last, point));
    ++point.tick;
    CHECK(SendBody(last, point));
    point.tick = last.tick - 20;
    CHECK_FALSE(SendBody(last, point));
}

TEST_CASE("The solver closes the gap once and chases neither a stopped object nor a shaking limb",
          "[physics][steer][req:features/physics:R1]")
{
    auto item = Sample(1000);
    const auto target = item;
    item.parts[0].position.x = 5;
    const auto dt = GENERATE(0.006f, 0.016f, 0.033f, 0.063f, 0.125f, 0.5f);
    for (int i = 0; i < 120; ++i)
    {
        const auto drive = SteerGroup(item, target, dt);
        auto& gap = item.parts[0].position.x;
        const float earlier = gap;
        gap += drive[0].linear.x * dt;
        CHECK(gap >= -0.0001f);
        CHECK(gap <= earlier + 0.0001f);
    }
    CHECK(item.parts[0].position.x < 0.01f);
    auto moving = target;
    moving.parts.front().linear.x = 300;
    CHECK(SteerGroup(target, moving, dt).front().linear.x == 0);
}

TEST_CASE("A knock is held only while lying and a get-up starts once",
          "[physics][knock-replay][req:features/physics:E14]")
{
    for (uint8_t state = 0; state <= 7; ++state)
        CHECK(HoldKnock(state) == (state == 1 || state == 3));
    CHECK(ReplayKnock(BodyPhase::Down, BodyPhase::Down, true) == KnockStep::Hold);
    CHECK(ReplayKnock(BodyPhase::Down, BodyPhase::Rising, true) == KnockStep::Rise);
    CHECK(ReplayKnock(BodyPhase::Rising, BodyPhase::Rising, true) == KnockStep::None);
    CHECK(ReplayKnock(BodyPhase::Standing, BodyPhase::Rising, true) == KnockStep::None);
    CHECK(ReplayKnock(BodyPhase::Standing, BodyPhase::Dead, false) == KnockStep::None);
    CHECK(ReplayKnock(BodyPhase::Down, BodyPhase::Dead, true) == KnockStep::Hold);
}

TEST_CASE("A copy's fall lasts from its owner's knock until the owner rises", "[physics][knock-hold][req:features/physics:E14]")
{
    const Fall told{.told = 1000}, seen{.seen = true};
    const auto lies = [](KnockStep aStep, bool aRead = true, uint8_t aKnock = 1) {
        return FallFacts{.copy = true, .knock = aKnock, .read = aRead, .step = aStep};
    };
    // It starts in the frame of the knock, in the lead-in too.
    for (const uint8_t state : {1, 2, 3, 4})
        CHECK(FollowFall({}, lies(KnockStep::Knock, true, state)) == seen);
    auto event = lies(KnockStep::None, false, 2);
    event.event = true;
    event.now = 1000;
    CHECK(FollowFall({}, event) == told);
    auto later = lies(KnockStep::None);
    later.now = 1000 + kToldFallMs;
    CHECK(FollowFall(told, later) == told); // The owner's body is still on its way.
    ++later.now;
    CHECK_FALSE(FollowFall(told, later)); // It never came: the owner rose without an event.
    CHECK(FollowFall(seen, later) == std::nullopt);
    later.read = false;
    CHECK(FollowFall(seen, later) == seen); // Once seen, only the owner's body ends it.
    CHECK(FollowFall(told, lies(KnockStep::Hold)) == seen);
    CHECK(FollowFall(seen, lies(KnockStep::Hold)) == seen);
    CHECK(FollowFall(seen, lies(KnockStep::None, false)) == seen); // No read of its ragdoll this frame.
    // It ends with the owner's rise, with the owner's body, and when it lies no longer or is no living copy.
    CHECK_FALSE(FollowFall(seen, lies(KnockStep::Rise)));
    CHECK_FALSE(FollowFall(seen, lies(KnockStep::None)));
    for (const uint8_t state : {0, 5, 6})
        CHECK_FALSE(FollowFall(seen, lies(KnockStep::Hold, true, state)));
    auto other = lies(KnockStep::Hold);
    other.dead = true;
    CHECK_FALSE(FollowFall(seen, other));
    other.dead = false;
    other.copy = false;
    CHECK_FALSE(FollowFall(seen, other));
    CHECK_FALSE(FollowFall({}, lies(KnockStep::None))); // Knocked in this game alone.
}

TEST_CASE("A script motion carries allowActivate separately through the wire",
          "[physics][motion][req:features/physics:E9]")
{
    for (const auto motion : {1u, 2u, 3u, 4u, 6u})
        for (const bool activate : {false, true})
        {
            const BodySetting setting{SubjectId{0x7998b}, motion, activate};
            BodySetting read;
            REQUIRE(Wire::FromBytes(Wire::ToBytes(setting), read));
            CHECK(read == setting);
            CHECK(ValidSetting(read));
        }
}

TEST_CASE("Only a still dynamic or character neighbor permits island sleep", "[physics][req:features/physics:E1]")
{
    for (const uint8_t motion : {1, 2, 3, 6, 7})
    {
        CHECK(StillToSleep(motion, 0.f, 0.f));
        CHECK(StillToSleep(motion, 1.9f, 0.05f));
        CHECK_FALSE(StillToSleep(motion, 2.f, 0.f));
        CHECK_FALSE(StillToSleep(motion, 0.f, 0.1f));
        CHECK_FALSE(StillToSleep(motion, 90.f, 0.f));
    }
    for (const uint8_t motion : {0, 4, 5, 8})
        CHECK_FALSE(StillToSleep(motion, 0.f, 0.f));
}

TEST_CASE("Played bodies and lying bones pass idle clutter while moving groups keep their original contacts",
          "[physics][played-ragdoll][req:features/physics:E5][req:features/physics:E7]")
{
    using namespace Coop::BodyGroups;
    const auto info = [](uint32_t layer, uint32_t group) { return layer | (group << 16); };
    const auto moving = info(4, kMovingFirst);
    CHECK_FALSE(WritesMoving(false));
    CHECK(WritesMoving(true));
    CHECK(Decide(moving, moving) == Meet::kEngine);
    CHECK(Decide(moving, info(4, kMovingFirst + 1)) == Meet::kCollide);
    for (const auto played : {info(4, kPlayed), info(32, kPlayed)})
    {
        for (const auto layer : {4u, 5u, 10u, 19u, 20u, 29u})
        {
            CHECK(Decide(played, info(layer, 12)) == Meet::kPass);
            CHECK(Decide(layer, played) == Meet::kPass);
            CHECK(Decide(layer, moving) == Meet::kEngine);
            CHECK(Decide(layer, layer) == Meet::kEngine);
        }
        CHECK(Decide(played, moving) == Meet::kCollide);
        CHECK(Decide(played, info(4, kPlayed)) == Meet::kPass);
        CHECK(Decide(played, info(32, kPlayed)) == Meet::kPass);
        for (const auto other : {info(1, 0), info(13, 0), info(30, 7), info(32, 9)})
        {
            CHECK(Decide(played, other) == Meet::kEngine);
            CHECK(Decide(moving, other) == Meet::kEngine);
        }
    }
}

TEST_CASE("An exhausted group pool recycles only after every rope link is released",
          "[physics][req:features/physics:E5]")
{
    using namespace Coop::BodyGroups;
    MovingGroups pool;
    const auto rope = pool.Take(12);
    CHECK(IsMoving(rope));
    REQUIRE(pool.Take(12) == rope);
    for (int i = 0; i < kMovingLast - kMovingFirst; ++i)
        REQUIRE(pool.Take(0) != rope);
    CHECK(pool.InUse() == kMovingLast - kMovingFirst + 1);
    CHECK(pool.Take(0) == 0);
    pool.Give(rope);
    CHECK(pool.Take(13) == 13);
    pool.Give(rope);
    CHECK(pool.Take(13) == rope);
    pool.Clear();
    CHECK(pool.InUse() == 0);
}

TEST_CASE("Only a forced hand release restores the last pose and only if the host heard one",
          "[physics][held-knock-rest][req:features/physics:R1]")
{
    const PlayerId holder{2};
    const SubjectId id{28};
    const LooseItem old{id, StackKey{ItemId{3}}, true, Grip{holder, ActionId{4}}};
    auto item = old;
    item.grip.reset();
    item.pose = {id, old.grip->action, 5, 65, 0, 30};
    auto update = DecideObject(holder, &old, item, nullptr);
    REQUIRE(update);
    CHECK(update->action == ObjectAction::ClearHand);
    CHECK(update->afterRelease == Placement::None);
    item.pose.action = ActionId{5};
    update = DecideObject(holder, &old, item, nullptr);
    REQUIRE(update);
    CHECK(update->action == ObjectAction::ClearHand);
    CHECK(update->afterRelease == Placement::Pending);
    item.pose.tick = 0;
    update = DecideObject(holder, &old, item, nullptr);
    REQUIRE(update);
    CHECK(update->afterRelease == Placement::None);
}
