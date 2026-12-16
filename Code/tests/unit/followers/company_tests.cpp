#include <array>
#include <catch2/catch.hpp>
#include <followers/rules/Company.h>

using namespace Coop;

TEST_CASE("A story package follows only its chosen leader and keeps native sneaking", "[followers]")
{
    FollowTarget target{{55, 12, 74}, 8, false, 32};
    FollowerEvent start{55, 74, FollowerWrite::StartProcedure, {}, 32};
    CHECK_FALSE(target.Original());
    CHECK(target.Substitute(start, false) == 8);
    CHECK_FALSE(target.Substitute(start, true));
    CHECK(target.Sneaking(74, true));
    ++start.package;
    CHECK_FALSE(target.Substitute(start, false));
    target.storyPackage = 0;
    CHECK(target.Original() == 74);
    CHECK_FALSE(target.Substitute(start, false));
    CHECK_FALSE(target.Sneaking(74, true));
    ++start.handle;
    CHECK_FALSE(target.Substitute(start, true));
    CHECK(target.Sneaking(start.handle, true));

    StoryPursuits story{{55, Pursuit{target.follower, 32}}};
    const auto check = [&](uint64_t aNow) {
        return CheckFollowers(aNow, 2000, {}, story, {}, {}, {}, {}, false, false, false, false, false);
    };
    CHECK_FALSE(check(1999));
    CHECK(check(2000) == 4000);
    story.at(55).retry = {300, 1};
    CHECK(check(300) == 2300);
    CHECK_FALSE(DecidePursuit(nullptr, story.at(55), {}, nullptr, 300));
}

TEST_CASE("A waiting follower stays visible but declines a leader and drops its retry", "[followers]")
{
    Companion dog{{19, 45, 76}, {SubjectId{9}, LifeId{2}}, true, true};
    const std::array party{Leader{PlayerId{1}, CharacterId{16}, {SubjectId{31}, LifeId{1}}, true, 13, true}};
    const FollowMember old{{19, 45}, party[0].character, 31, {60, 3}};
    auto next = ObserveFollower(dog, &old);
    REQUIRE(next);
    CHECK(next->prefers == old.prefers);
    const auto plan = DecideFollower(&dog, *next, party, party[0].player, nullptr, 60);
    REQUIRE(plan.visible);
    CHECK(plan.visible->waiting);
    CHECK_FALSE(plan.target);
    CHECK_FALSE(plan.step.retry.remaining);
    CHECK_FALSE(DecideFollower(nullptr, old, party, {}, nullptr, 60).step.retry.remaining);
    ++dog.ref.handle;
    CHECK(ObserveFollower(dog, &*next)->prefers == CharacterId{});
    std::array saved{Character{old.prefers}};
    CHECK(KeepPreference(saved, old.prefers));
    CHECK_FALSE(KeepPreference(saved, CharacterId{91}));
}

TEST_CASE("Follower presses recheck the player and consume a target once per batch", "[followers]")
{
    Companion dog{{19, 45, 76}, {SubjectId{9}, LifeId{2}}};
    dog.active = true;
    FollowerInput input{true, true};
    CHECK(DecideFollowerPress(input, &dog, ActorLife{}) == FollowerPressStep::Block);
    CHECK(DecideFollowerPress(input, &dog, dog.body) == FollowerPressStep::Send);
    input.sneaking = true;
    CHECK(DecideFollowerPress(input) == FollowerPressStep::Native);
    CHECK(BlockFollowerInventory(true, true));
    CHECK_FALSE(BlockFollowerInventory(true, false));
    std::array party{Leader{PlayerId{1}, CharacterId{16}, {SubjectId{31}, LifeId{1}}, true, 13}};
    const FollowerRequest request{party[0].player, {party[0].body, dog.body, 21}};
    const CompanionScene scene{{{19, dog}}};
    REQUIRE(ChooseActivation(request, scene, party, {}));
    CHECK_FALSE(ChooseActivation(request, scene, party, {19}));
    party[0].alive = false;
    CHECK_FALSE(ChooseActivation(request, scene, party, {}));
    const LineCause line{{}, {}, PlayerId{7}}, script{{}, {}, PlayerId{2}};
    CHECK(AttributeOrder({}, {&line, &script, WorldId{3}}).cause.player == line.player);
    CHECK(AttributeOrder({}, {nullptr, &script, WorldId{3}}).world == WorldId{3});
}

TEST_CASE("An unloaded horse keeps its preference while a replacement misses the trip", "[followers]")
{
    Companion horse{{13, 14, 15}, {SubjectId{13}, LifeId{2}}};
    horse.owned = horse.mount = true;
    CompanionScene scene{{{13, horse}}, 13};
    const std::array party{Leader{PlayerId{1}, CharacterId{16}, {SubjectId{31}, LifeId{1}}, true, 13}};
    const auto saved = RememberHorses({}, scene, party, party[0].player, {});
    CHECK(saved.changed);
    CHECK(RememberHorses(saved.horses, {}, party, {}, {}).horses == saved.horses);
    TravelSignal signal;
    CHECK(CompanionsOnTrip(signal, scene, party, saved.horses, {}).empty());
    signal.fast = true;
    CHECK(CompanionsOnTrip(signal, scene, party, saved.horses, {}).contains(13));
    signal.personal = true;
    CHECK_FALSE(PartyDeparture(signal));
    CHECK(DecideBring(horse.ref, nullptr, nullptr, {}) == BringStep::Wait);
    CHECK(DecideBring(horse.ref, &horse, &horse.body, {}) == BringStep::Skip);
    CHECK(Companion::ArrivalMove(true, true) == CompanionMove::Rider);
    ++scene.actors.at(13).ref.handle;
    scene.lastHorse = 0;
    CHECK(RememberHorses(saved.horses, scene, party, {}, {}).horses.empty());
    CHECK(DecideBring(horse.ref, &scene.actors.at(13), nullptr, {}) == BringStep::Replaced);
    CHECK_FALSE(FinishBringing(true, BringUntil(0, 40), 5039));
    CHECK(FinishBringing(true, BringUntil(5040, 100), 5040));
}
