#include <array>
#include <catch2/catch.hpp>
#include <limits>
#include <scripts/DirectTypes.h>
#include <scripts/ScriptCallbacks.h>
#include <scripts/rules/Sight.h>

using namespace Coop;

namespace
{
constexpr WorldId world{5};
constexpr PlayerId host{1}, guest{2};
constexpr ActorLife first{SubjectId{11}, LifeId{1}}, second{SubjectId{22}, LifeId{1}};
constexpr SightQuestion wall{{{}, 0x709d4}};
constexpr uint32_t copy = 0xff001234;
ScriptView Party()
{
    return {world, host, host, {{host, first}, {guest, second, ActorKey{world, second, copy}, 92}}};
}
} // namespace

TEST_CASE("Compare the minimum once, including a negative or an upper bound", "[conditions][questions]")
{
    SpatialAnswer distance(SpatialQuestion::Condition(1).test);
    distance.Include(900.);
    distance.Include(static_cast<double>(std::numeric_limits<float>::max()));
    distance.Include(-1.);
    distance.Include(100.);
    CHECK(distance.value == 100.);
    CHECK_FALSE(DirectTest::Passes(static_cast<float>(distance.value), 2, 500.f));
    CHECK_FALSE(DirectTest::Passes(static_cast<float>(distance.value), 1, 100.f));
    CHECK(DirectTest::Passes(static_cast<float>(distance.value), 5, 100.f));
    CHECK_FALSE(distance.Complete());
    distance.Include(0.);
    CHECK(distance.Complete());
    CHECK(SpatialQuestion::Condition(27).firstReference);
    CHECK(SpatialQuestion::Condition(230).secondReference);
    CHECK_FALSE(SpatialQuestion::Condition(639).secondReference);
    CHECK_FALSE(SpatialQuestion::Condition(360).firstReference);
    CHECK(SpatialQuestion::Condition(77).test == SpatialTest::None);
    SpatialAnswer place(SpatialQuestion::Condition(359).test);
    place.Include(0.);
    place.Include(1.);
    CHECK(place.Complete());
    CHECK_FALSE(DirectTest::Passes(static_cast<float>(place.value), 0, 0.f));
}

TEST_CASE("A story event names its own character, an ordinary watcher can ask everyone",
          "[conditions][req:party/who-the-player-is:R4]")
{
    auto view = Party();
    const auto deed = SpatialQuestion::Event(view, 91, std::array{32u, 92u});
    REQUIRE(deed);
    CHECK(deed->line.character == second);
    CHECK_FALSE(SpatialQuestion::Party(*deed));
    CHECK_FALSE(SpatialQuestion::Event(view, 91, std::array{91u, 92u}));
    CHECK_FALSE(SpatialQuestion::Event(view, 91, std::array{0u, 99u}));
    CHECK_FALSE(SpatialQuestion::Includes(view.party.front(), second));
    CHECK(SpatialQuestion::Includes(view.party.back(), second));
    view.party.back().alive = false;
    CHECK_FALSE(SpatialQuestion::Includes(view.party.back(), {}));
    auto timer = *deed;
    timer.timer = true;
    CHECK(SpatialQuestion::Party(timer));
    timer.personal = true;
    CHECK_FALSE(SpatialQuestion::Party(timer));
    CHECK(SpatialQuestion::Party(ScriptCause{world}));
    CHECK_FALSE(SpatialQuestion::Party(ScriptCause{world, {{}, {}, host, first}}));
}

TEST_CASE("A delayed negative sight check blocks its OR group and reuses only the visited prefix",
          "[conditions][questions][sight]")
{
    SightCallbacks sight;
    ConditionKey scene{13, 42};
    bool flag{};
    ConditionPass pass = sight.Begin(scene);
    CHECK_FALSE(pass.Replay(1, flag));
    CHECK(pass.Record(1, true, true)); // random roll
    CHECK_FALSE(pass.Record(3, false, false)); // skipped item 2 never ran
    pass.waiting = true;
    CHECK_FALSE(pass.Record(4, true, false)); // a negation would have passed
    CHECK(pass.Replay(5, flag) == false); // do not execute the alternative
    sight.Defer(scene, std::move(pass));
    auto other = scene;
    other.character = second;
    CHECK(sight.Begin(other).prefix.empty());
    auto resume = sight.Begin(scene);
    CHECK(resume.Replay(1, flag) == true);
    CHECK(flag);
    CHECK(resume.Replay(3, flag) == false);
    CHECK_FALSE(flag);
    CHECK_FALSE(resume.Replay(4, flag));
    CHECK(resume.Record(4, true, false));
    CHECK(sight.Begin(scene).prefix.empty());
}

TEST_CASE("One camera cannot answer for someone else, a retired target or an earlier life",
          "[conditions][questions][sight]")
{
    SightCallbacks sight;
    auto view = Party();
    const ActorFacts viewer{second, guest, true, true};
    CHECK_FALSE(sight.Read(view, wall, false).has_value());
    const auto frame = sight.Refresh(view, 0);
    REQUIRE(frame.requests.size() == 1);
    const auto check = frame.requests.front().check;
    REQUIRE(CanCheckSight(check, second));
    CHECK_FALSE(CanCheckSight(check, first));
    CHECK_FALSE(CanCheckSight({check.ticket, second, {{}, copy}}, second));
    sight.Report(host, viewer, {check, true, true});
    auto wrong = check;
    ++wrong.target.placed;
    sight.Report(guest, viewer, {wrong, true, true});
    CHECK_FALSE(sight.Read(view, wall, false).has_value());
    sight.Report(guest, viewer, {check, true, true});
    CHECK(sight.Read(view, wall, false) == true);
    sight.Report(guest, viewer, {check, true, false});
    CHECK(sight.Read(view, wall, false) == true);
    REQUIRE(sight.Refresh(view, 100).requests.size() == 1);
    CHECK(sight.Read(view, wall, false) == true);
    view.party[1].body.life = LifeId{2};
    CHECK_FALSE(sight.Read(view, wall, false).has_value());
    view.party[1].alive = false;
    CHECK(sight.Read(view, wall, false) == false);
    CHECK(sight.Read(view, wall, true) == true);
    view.targets[copy + 1] = second;
    SightQuestion npc{SightQuestion::Target(view, copy + 1)};
    REQUIRE(npc.target.body == second);
    view.targets.clear();
    CHECK_FALSE(npc.Current(view));
    CHECK(SightQuestion::Target(view, copy + 1) == SightTarget{});
}

TEST_CASE("A waiting stack is retired exactly once and never crosses a world boundary", "[questions][sight]")
{
    ScriptCallbacks vm(Party());
    const auto view = vm.View();
    CHECK(vm.sight.Read(*view, wall, true) == true);
    CHECK_FALSE(vm.sight.Read(*view, {wall.target, second}, true).has_value());
    REQUIRE(vm.sight.Wait(1, 5, wall));
    REQUIRE(vm.sight.Wait(2, 6, wall));
    vm.End(1);
    CHECK(vm.sight.Waiting());
    const auto closing = vm.sight.Close();
    REQUIRE(closing.size() == 1);
    CHECK(closing.front().stack == 6);
    CHECK_FALSE(vm.sight.Waiting());
    CHECK(vm.sight.Close().empty());
    CHECK_FALSE(vm.sight.Wait(3, 7, wall));
}

TEST_CASE("Live, replaced and loaded timers distinguish an ongoing watcher from an owner's effect",
          "[questions][sight][req:party/who-the-player-is:R3]")
{
    const auto view = Party();
    ScriptCallbacks vm(view);
    constexpr uint64_t trigger = 0xffff00001234;
    const ScriptCause entered{world, {{}, {}, guest, second}};
    const ScriptCause personal{world, {{}, {}, host, first}, -1, true};
    const auto update = NativeKind{"Form", "RegisterForUpdate"}.timer;
    const auto distance = NativeKind{"ObjectReference", "GetDistance"}.task;
    const auto los = NativeKind{"Actor", "HasLOS"}.task;
    const auto near = [&](const ScriptCause& cause) {
        return ScriptQuestion::Ask(view, cause, distance, 0x1234, copy).test;
    };
    vm.Registered(trigger, update, entered);
    const auto live = vm.Event({trigger, "OnUpdate"}, {});
    REQUIRE(live);
    CHECK(near(*live) == SpatialTest::Distance);
    CHECK(near(entered) == SpatialTest::None);
    CHECK(ScriptQuestion::Ask(view, *live, los, 0x1234, 0x14).test == SpatialTest::Sight);
    CHECK_FALSE(ScriptQuestion::Ask(view, *live, los, 0x1234, 0x14).subject);
    CHECK(ScriptQuestion::Ask(view, entered, los, 0x14, 0x1234).only == second);
    vm.Registered(trigger, update, personal);
    const auto replaced = vm.Event({trigger, "OnUpdate"}, {});
    REQUIRE(replaced);
    CHECK(near(*replaced) == SpatialTest::None);
    CHECK(ScriptQuestion::Ask(view, *replaced, los, 0x14, 0x1234).test == SpatialTest::None);
    CHECK(ScriptQuestion::Registration(view, 0xffff00000014) == first);
    CHECK(ScriptQuestion::Registration(view, trigger) == ActorLife{});
    ScriptCallbacks loaded(view);
    const auto resumed = loaded.Native(1, trigger);
    CHECK(near(resumed.cause) == SpatialTest::Distance);
    auto away = view;
    away.local = guest;
    CHECK(ScriptQuestion::Ask(away, *live, distance, 0x1234, 0x14).test == SpatialTest::None);
    CHECK(ScriptQuestion::Ask(view, *live, distance, 0x1234, 0x5678).test == SpatialTest::None);
    CHECK(ScriptQuestion::Ask(view, *live, NativeTask::Other, 0x14, 0x5678).test == SpatialTest::None);
    PlaceChoice choice;
    CHECK(choice.Prefer(false, 900.f));
    CHECK(choice.Prefer(false, 100.f));
    CHECK(choice.Prefer(true, 500.f));
    CHECK_FALSE(choice.Prefer(false, 20.f));
}

TEST_CASE("Spells preserve the victim and read explicit and implicit player facts on the caster",
          "[conditions][magic][req:party/who-the-player-is:R4]")
{
    CHECK_FALSE(DirectTest{448}.Redirect().runOnCharacter);
    CHECK(DirectTest{448, true}.Redirect().runOnCharacter);
    for (uint16_t i = 0; i < 4; ++i)
    {
        const auto read = DirectTest{static_cast<uint16_t>(129 + i)}.Redirect();
        CHECK(read.function == 68 + i);
        CHECK(read.runOnCharacter);
    }
    for (const auto function : {375, 376, 403, 459})
        CHECK_FALSE(DirectTest{static_cast<uint16_t>(function), true}.Redirect().runOnCharacter);
    CHECK(DirectTest{45, true}.Redirect().runOnCharacter);
}

TEST_CASE("Idle cameras send nothing, active cameras keep their last sight through a late or unready refresh",
          "[conditions][questions][sight]")
{
    auto view = Party();
    SightCallbacks sight;
    const ActorFacts viewer{second, guest, true, true};
    REQUIRE_FALSE(sight.Read(view, wall, false).has_value());
    auto frame = sight.Refresh(view, 20);
    REQUIRE(frame.requests.size() == 1);
    sight.Report(guest, viewer, {frame.requests[0].check, true, true});
    CHECK(sight.Refresh(view, 300).requests.empty());
    REQUIRE(sight.Read(view, wall, false) == true);
    frame = sight.Refresh(view, 330);
    REQUIRE(frame.requests.size() == 1);
    const auto check = frame.requests[0].check;
    CHECK(sight.Read(view, wall, false) == true);
    CHECK(sight.Refresh(view, 500).requests.empty());
    const auto retry = sight.Refresh(view, 2500);
    REQUIRE(retry.requests.size() == 1);
    CHECK(retry.requests[0].check == check);
    sight.Report(guest, viewer, {check, false, false});
    CHECK(sight.Read(view, wall, false) == true);
    view.party.pop_back();
    CHECK(SpatialQuestion::Solo(view));
    CHECK(ScriptQuestion::Ask(view, ScriptCause{world}, NativeTask::Distance, 0x14, 0x1234).test == SpatialTest::None);
    CHECK(sight.Read(view, wall, false) == false);
}

TEST_CASE("A dead viewer cannot veto last loss and a new life needs its own first report", "[questions][sight]")
{
    auto view = Party();
    SightCallbacks sight;
    CHECK_FALSE(sight.Read(view, wall, false).has_value());
    const auto work = sight.Refresh(view, 25);
    REQUIRE(work.requests.size() == 1);
    const auto before = work.requests.front().check;
    sight.Report(guest, {second, guest, true, true}, {before, true, true});
    CHECK(sight.Read(view, wall, false) == true);
    view.party.back().alive = false;
    CHECK(sight.Refresh(view, 50).requests.empty());
    CHECK(sight.Read(view, wall, false) == false);
    view.party.back().body.life = LifeId{2};
    view.party.back().alive = true;
    CHECK_FALSE(sight.Read(view, wall, false).has_value());
    const auto renewed = sight.Refresh(view, 75);
    REQUIRE(renewed.requests.size() == 1);
    CHECK(renewed.requests.front().check.viewer == view.party.back().body);
    CHECK(renewed.requests.front().check.ticket != before.ticket);
}
