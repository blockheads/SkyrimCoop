#include <catch2/catch.hpp>
#include <copy/rules/Representation.h>
using namespace Coop;

TEST_CASE("The registration, model and graph have separate lifetimes", "[copies][lifetime]")
{
    constexpr ActorLife life{SubjectId{2}, LifeId{3}};
    const ActorKey key{WorldId{1}, life, 33, 4, 5, 6};
    const ActorReport target{life};
    const Representation row{{PlayerId{7}, true, target}, key, true};
    CHECK(AllowActivity(nullptr, key, false, Activity::Script));
    CHECK(CurrentCallback(&row, key));
    NativeActor seen{key, true};
    ++seen.key.graph;
    CHECK_FALSE(CurrentCallback(&row, seen.key));
    CHECK(DecideBuild(key.world, life, &target, key, seen) == BuildStep::Ready);
    seen.key.model = 0;
    CHECK(DecideBuild(key.world, life, &target, key, seen) == BuildStep::Wait);
    ++seen.key.registration;
    CHECK(DecideBuild(key.world, life, nullptr, key, seen) == BuildStep::Stale);
    CHECK(DecideBuild(WorldId{2}, life, &target, {}, seen) == BuildStep::Stale);
}

TEST_CASE("A higher head tracking slot wins over aim and a dead actor looks nowhere", "[headtrack]")
{
    Tracking aim;
    aim.firstPerson = true;
    aim.aimYaw = 0.75f;
    aim.slots.front() = ActorLife{SubjectId{5}, LifeId{1}};
    aim.slots.back() = ActorLife{SubjectId{6}, LifeId{2}};
    ActorCondition state;
    CHECK(ThirdPersonGaze(aim, state).target == aim.slots.back());
    state.dead = true;
    CHECK(ThirdPersonGaze(aim, state) == Gaze{});
}
