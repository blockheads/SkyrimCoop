#include <array>
#include <catch2/catch.hpp>
#include <limits>
#include <world/rules/Visuals.h>

using namespace Coop;

TEST_CASE("Only the host's world scripts and interpreter relay standalone visuals", "[world][visual]")
{
    CHECK(RelayVisual(true, false, true, false));
    CHECK(RelayVisual(true, true, false, false));
    CHECK_FALSE(RelayVisual(true, true, true, true));
    CHECK_FALSE(RelayVisual(false, true, false, false));
    CHECK_FALSE(RelayVisual(true, false, false, false));
}

TEST_CASE("A scripted visual names a life or a placed or shared reference", "[world][visual]")
{
    constexpr ActorLife player{SubjectId{2}, LifeId{5}}, guard{SubjectId{7}, LifeId{12}};
    constexpr std::array actors{ActorSource{guard, 0x155aa, 10}};
    CHECK(NameVisual({0x14, true}, 1, player, actors, {}).body == player);
    CHECK(NameVisual({0xff001234, true, guard}, 9, player, actors, {}).body == guard);
    CHECK(NameVisual({0x155aa, true}, 10, player, actors, {}).body == guard);
    CHECK(NameVisual({0x155aa, true}, 11, player, actors, {}) == VisualTarget{});
    WorldVisual effect{{{}, {0xff001234}}, {}, 0x122, -1.f};
    CHECK_FALSE(ValidVisual(effect));
    effect.target.object.birth = ActionId{7};
    CHECK(ValidVisual(effect));
    effect.facing.object.form = 0x14;
    CHECK_FALSE(ValidVisual(effect));
    effect.facing = {player};
    effect.form = 0xff000023;
    CHECK_FALSE(ValidVisual(effect));
}

TEST_CASE("Visual snapshots only carry what is still running", "[world][visual]")
{
    const VisualTarget object{{}, {0x1234}};
    VisualCue cue{42, 0, 0x122, 5.f, 2.f};
    auto visual = DescribeVisual(cue, object, {}, true);
    REQUIRE(visual);
    CHECK(visual->seconds == 3.f);
    Showing showing{*visual, 10};
    CHECK(DecideVisual(showing, 1010, false, true, 1).seconds == 2.f);
    CHECK(DecideVisual(showing, 3010, false, false, 0).step == VisualStep::Forget);
    showing.shown = true;
    showing.model = 1;
    CHECK(DecideVisual(showing, 100, false, true, 1).step == VisualStep::Wait);
    CHECK(DecideVisual(showing, 100, false, true, 2).step == VisualStep::Draw);
    CHECK(DecideVisual(showing, 100, true, true, 2).step == VisualStep::Forget);
    cue.age = 5.f;
    CHECK_FALSE(DescribeVisual(cue, object, {}, true));
    cue.lifetime = -1.f;
    CHECK(DescribeVisual(cue, object, {}, true));
    cue.finished = true;
    CHECK_FALSE(DescribeVisual(cue, object, {}, true));
    visual = DescribeVisual(cue, object, {}, false);
    REQUIRE(visual);
    CHECK(visual->flash);
    CHECK(DecideVisual({*visual, 0}, 1001, false, true, 0).step == VisualStep::Forget);
    cue.lifetime = std::numeric_limits<float>::infinity();
    CHECK_FALSE(DescribeVisual(cue, object, {}, false));
    const auto stop = DescribeVisual({.form = 0x122, .stop = true}, object, {}, false);
    REQUIRE(stop);
    CHECK(DecideVisual({*stop, 0}, 100, false, false, 0).step == VisualStep::Stop);
}

TEST_CASE("A scripted subgraph event is a single bounded actor cue", "[world][visual][req:party/the-partys:R10]")
{
    const VisualTarget dragon{{SubjectId{10}, LifeId{2}}};
    VisualCue cue{.target = 12, .subgraph = "SkinFadeOut"};
    const auto event = DescribeVisual(cue, dragon, {}, false);
    REQUIRE(event);
    CHECK(event->flash);
    CHECK_FALSE(DescribeVisual(cue, dragon, {}, true));
    CHECK_FALSE(DescribeVisual(cue, {{}, {0x234}}, {}, false));
    CHECK_FALSE(DescribeVisual(cue, dragon, dragon, false));
    cue.form = 10;
    CHECK_FALSE(DescribeVisual(cue, dragon, {}, false));
    cue.form = 0;
    cue.subgraph = std::string("A\0B", 3);
    CHECK_FALSE(DescribeVisual(cue, dragon, {}, false));
    cue.subgraph.assign(kSubgraphLength + 1, 'S');
    CHECK_FALSE(DescribeVisual(cue, dragon, {}, false));
}

TEST_CASE("A host script's clear of every temp effect relays as one kind of visual",
          "[world][visual][req:general/same-on-every-game:R2]")
{
    // Game.ClearTempEffects (55562 -> 41398): a host world script or the interpreter, never a guest or teardown.
    CHECK(RelayVisual(true, false, true, false));
    CHECK(RelayVisual(true, true, false, false));
    CHECK_FALSE(RelayVisual(false, false, true, false));
    CHECK_FALSE(RelayVisual(true, false, false, false));
    CHECK_FALSE(RelayVisual(true, false, true, true));
    const VisualCue cue{.stop = true, .clear = true};
    const auto clear = DescribeVisual(cue, {}, {}, false);
    REQUIRE(clear);
    CHECK(ClearsEffects(*clear));
    CHECK(ValidVisual(*clear));
    CHECK_FALSE(DescribeVisual(cue, {}, {}, true));
    const WorldVisual stop{{{}, {0x1234}}, {}, 0x122, 0.f, true};
    CHECK(ValidVisual(stop));
    CHECK_FALSE(ClearsEffects(stop));
    CHECK_FALSE(ValidVisual(WorldVisual{.seconds = -1.f, .stop = true}));
    CHECK_FALSE(ValidVisual(WorldVisual{.stop = true, .camera = true}));
    CHECK_FALSE(ValidVisual(WorldVisual{.stop = true, .subgraph = "SkinFadeOut"}));
    CHECK_FALSE(ValidVisual(WorldVisual{}));
}

TEST_CASE("A game clears its temp effects only after landing the trips ordered before the clear",
          "[world][visual][travel][req:general/same-on-every-game:R2]")
{
    constexpr ActionId vision{7}, back{9};
    CHECK_FALSE(ClearAfter({}));
    CHECK(ClearDue(std::nullopt, std::array{vision}));
    const std::array travelling{vision};
    const auto after = ClearAfter(travelling);
    REQUIRE(after);
    CHECK(*after == vision);
    CHECK_FALSE(ClearDue(after, travelling));
    CHECK(ClearDue(after, {}));
    CHECK(ClearDue(after, std::array{back}));
    const std::array both{vision, back};
    CHECK(ClearAfter(both) == back);
    CHECK_FALSE(ClearDue(back, both));
    CHECK_FALSE(ClearDue(back, std::array{back}));
}
