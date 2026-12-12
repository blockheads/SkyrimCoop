#include <catch2/catch.hpp>
#include <copy/rules/Representation.h>
#include <limits>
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

TEST_CASE("A registered copy never runs local AI or damage while its serial view catches up", "[copies]")
{
    for (const auto activity : {Activity::Ai, Activity::Damage, Activity::Script, Activity::Award})
    {
        CHECK(AllowEngineActivity(false, activity));
        CHECK_FALSE(AllowEngineActivity(true, activity));
        CHECK_FALSE(AllowEngineActivity(true, activity, true));
    }
    CHECK_FALSE(AllowEngineActivity(true, Activity::Render));
    CHECK(AllowEngineActivity(true, Activity::Render, true));
}

TEST_CASE("Unfinished native writes are checked without reissuing the command", "[copies][hands]")
{
    const ActorKey key{WorldId{1}, {SubjectId{2}, LifeId{3}}, 33, 4, 5, 6};
    for (const auto step : {BuildStep::Inventory, BuildStep::Hands, BuildStep::State})
        CHECK(AfterBuild(step, step, key, key) == BuildWork::Observe);
    CHECK(AfterBuild(BuildStep::Hands, BuildStep::State, key, key) == BuildWork::Apply);
    CHECK(AfterBuild(BuildStep::Paint, BuildStep::Paint, key, key) == BuildWork::Sleep);
    CHECK(AfterBuild(BuildStep::Hands, BuildStep::Ready, key, key) == BuildWork::Sleep);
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

TEST_CASE("Only well formed face data reaches a player's copies", "[copies][copy-looks]")
{
    const PlayerId host{1};
    const ActorRole role{{SubjectId{3}, LifeId{4}}, PlayerId{2}, true};
    ActorReport report{role.body, {7, 0x13746, "Ria", true, 50}};
    report.looks.tints.push_back({"textures/face.dds", 0.75f, 0, 1});
    const auto accepts = [&] { return DecideActorReport(host, role.owner, &role, report, false).has_value(); };
    CHECK(accepts());
    report.looks.tints.front().Alpha = 1.5f;
    CHECK_FALSE(accepts());
    report.looks.tints.front().Alpha = 1.f;
    report.looks.tints.front().Name = "../other.dds";
    CHECK_FALSE(accepts());
    report.looks.tints.clear();
    report.looks.face.sliders[0] = std::numeric_limits<float>::infinity();
    CHECK_FALSE(accepts());
}
