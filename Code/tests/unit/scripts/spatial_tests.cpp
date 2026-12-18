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

TEST_CASE("A waiting negative sight test leaves the new walk to measure distance again", "[conditions][questions][sight]")
{
    SightAnswer answer;
    answer.Include(false);
    answer.Include({});
    REQUIRE_FALSE(answer.Result().has_value());
    CHECK(DirectTest::Passes(180.f, 4, 200.f));
    // The next native walk can reject the earlier distance before reaching the now-negative camera.
    CHECK_FALSE(DirectTest::Passes(450.f, 4, 200.f));
    SightAnswer fresh;
    fresh.Include(false);
    fresh.Include(false);
    REQUIRE(fresh.Result() == false);
    CHECK(DirectTest::Passes(*fresh.Result() ? 1.f : 0.f, 0, 0.f));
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
    CHECK(sight.Read(view, wall, false) == false);
    CHECK(sight.Refresh(view, 100).requests.empty());
    CHECK(sight.Read(view, wall, false) == false);
    view.party[1].body.life = LifeId{2};
    CHECK_FALSE(sight.Read(view, wall, false).has_value());
    view.party[1].alive = false;
    CHECK(sight.Read(view, wall, false) == false);
    CHECK(sight.Read(view, wall, true) == true);
    view.targets[copy + 1] = second;
    const SightQuestion npc{SightQuestion::Target(view, copy + 1)};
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
    CHECK(vm.sight.Wait({0, 1, 12}, wall) == ScriptPost::Refused);
    CHECK(vm.sight.Wait({5, 0, 12}, wall) == ScriptPost::Refused);
    CHECK(vm.sight.Wait({5, 1, 0}, wall) == ScriptPost::Refused);
    CHECK_FALSE(vm.sight.Waiting());
    constexpr WaitingStack ended{5, 1, 12}, live{6, 2, 12};
    REQUIRE(vm.sight.Wait(ended, wall) == ScriptPost::Queued);
    REQUIRE(vm.sight.Wait(live, wall) == ScriptPost::Queued);
    vm.End(ended.instance);
    CHECK(vm.sight.Waiting());
    const auto closing = vm.sight.Close(false);
    REQUIRE(closing.size() == 1);
    CHECK(closing.front().stack == live);
    CHECK_FALSE(closing.front().sees);
    CHECK_FALSE(vm.sight.Waiting());
    CHECK(vm.sight.Close(false).empty());
    CHECK(vm.sight.Wait({7, 3, 12}, wall) == ScriptPost::Refused);
}

TEST_CASE("A sight result already drained retains the original stack and VM", "[questions][sight]")
{
    const auto view = Party();
    SightCallbacks sight;
    constexpr WaitingStack firstCall{5, 1, 12}, next{5, 2, 12};
    REQUIRE_FALSE(sight.Read(view, wall, false).has_value());
    REQUIRE(sight.Wait(firstCall, wall) == ScriptPost::Queued);
    const auto sent = sight.Refresh(view, 0);
    REQUIRE(sent.requests.size() == 1);
    sight.Report(guest, {second, guest, true, true}, {sent.requests.front().check, true, true});
    const auto ready = sight.Refresh(view, 25);
    REQUIRE(ready.results.size() == 1);
    sight.End(firstCall.instance);
    const SightQuestion door{{{}, 0x709d5}};
    REQUIRE(sight.Wait(next, door) == ScriptPost::Queued);
    CHECK(ready.results.front().stack == firstCall);
    CHECK(ready.results.front().sees);
    CHECK(sight.Close(true).empty());
    CHECK_FALSE(sight.Waiting());
    CHECK(sight.Close(false).empty());
    CHECK(sight.Wait(next, wall) == ScriptPost::Replaced);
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
    const ScriptCallbacks loaded(view);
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

TEST_CASE("Sight between two players keeps the viewer instead of polling the party", "[questions][sight]")
{
    auto view = Party();
    constexpr ActorLife third{SubjectId{33}, LifeId{3}};
    view.party.push_back({PlayerId{3}, third, ActorKey{world, third, copy + 1}, 93});
    const ScriptCause deed{world, {{}, {}, guest, second}};
    const ScriptCause timer{.world = world, .timer = true};
    CHECK(ScriptQuestion::Ask(view, deed, NativeTask::Sight, copy, copy + 1).only == second);
    CHECK(ScriptQuestion::Ask(view, deed, NativeTask::Sight, 0x14, copy + 1).only == second);
    CHECK(ScriptQuestion::Ask(view, timer, NativeTask::Sight, copy + 1, copy).only == third);
    CHECK(ScriptQuestion::Ask(view, timer, NativeTask::Sight, 0x14, copy).test == SpatialTest::None);
    auto guestTimer = deed;
    guestTimer.timer = true;
    CHECK(ScriptQuestion::Ask(view, guestTimer, NativeTask::Sight, 0x14, copy + 1).only == second);
    CHECK(ScriptQuestion::Ask(view, guestTimer, NativeTask::Sight, 0x14, wall.target.placed).only == ActorLife{});
    CHECK(ScriptQuestion::Ask(view, timer, NativeTask::Distance, copy, copy + 1).test == SpatialTest::None);
    CHECK(SightQuestion::Target(view, copy + 1).body == third);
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

TEST_CASE("A shared read judged for another player's character reads Skyrim's player",
          "[conditions][dialogue][req:party/who-the-player-is:R4]")
{
    // Lydia's recruit line (INFO B0EE9): GetRelationshipRank with no reference reads the judged character.
    for (const uint16_t function : {375, 376, 403, 459})
    {
        CHECK(DirectTest::PlayerStandsIn(function, false, false, true) == PlayerSwap{false, true});
        CHECK(DirectTest::PlayerStandsIn(function, false, true, false) == PlayerSwap{true, false});
        CHECK(DirectTest::PlayerStandsIn(function, false, false, false) == PlayerSwap{});
        CHECK(DirectTest::PlayerStandsIn(function, true, true, true) == PlayerSwap{});
    }
    CHECK(DirectTest::PlayerStandsIn(71, false, false, true) == PlayerSwap{});
    CHECK(DirectTest::PlayerStandsIn(72, false, false, true) == PlayerSwap{});
}

TEST_CASE("Sight survives a delayed renewal until the camera reports loss or stops watching", "[questions][sight]")
{
    const auto view = Party();
    SightCallbacks sight;
    const ActorFacts viewer{second, guest, true, true};
    REQUIRE_FALSE(sight.Read(view, wall, false).has_value());
    auto frame = sight.Refresh(view, 20);
    REQUIRE(frame.requests.size() == 1);
    const auto check = frame.requests.front().check;
    sight.Report(guest, viewer, {check, false, false});
    CHECK(sight.Read(view, wall, false) == false);
    sight.Report(guest, viewer, {check, true, true});
    for (uint64_t now = 120; now < 3020; now += 100)
    {
        CHECK(sight.Refresh(view, now).requests.empty());
        CHECK(sight.Read(view, wall, false) == true);
    }
    frame = sight.Refresh(view, 3020);
    REQUIRE(frame.requests.size() == 1);
    const auto renewal = frame.requests.front().check;
    REQUIRE(renewal == check); // Demand extends a single ordered watch.
    CHECK(sight.Read(view, wall, false) == true);
    CHECK(sight.Refresh(view, 4020).requests.empty());
    CHECK(sight.Read(view, wall, false) == true);
    sight.Report(guest, viewer, {check, true, false});
    CHECK(sight.Read(view, wall, false) == false);
    sight.Report(guest, viewer, {renewal, true, true});
    CHECK(sight.Read(view, wall, false) == true);
    CHECK(sight.Refresh(view, 7020).requests.empty());
    CHECK_FALSE(sight.Read(view, wall, false).has_value());
    const auto fresh = sight.Refresh(view, 7025);
    REQUIRE(fresh.requests.size() == 1);
    CHECK(fresh.requests.front().check.ticket != check.ticket);
    sight.Report(guest, viewer, {check, true, true});
    CHECK_FALSE(sight.Read(view, wall, false).has_value());
}

TEST_CASE("A stack gets one second from its first active frame even when the previous frame is old", "[questions][sight]")
{
    const auto view = Party();
    SightCallbacks sight;
    REQUIRE(sight.Refresh(view, 10).requests.empty());
    constexpr WaitingStack stack{1, 10, 12};
    REQUIRE(sight.Wait(stack, wall) == ScriptPost::Queued);
    const auto sent = sight.Refresh(view, 2100);
    REQUIRE(sent.requests.size() == 1);
    CHECK(sent.results.empty());
    CHECK(sight.Refresh(view, 3099).results.empty());
    const auto expired = sight.Refresh(view, 3100);
    REQUIRE(expired.results.size() == 1);
    CHECK_FALSE(expired.results.front().sees);
}

TEST_CASE("A fresh read as the host resumes can renew a camera that is still active", "[questions][sight]")
{
    const auto view = Party();
    SightCallbacks sight;
    REQUIRE_FALSE(sight.Read(view, wall, false).has_value());
    const auto sent = sight.Refresh(view, 100);
    REQUIRE(sent.requests.size() == 1);
    REQUIRE_FALSE(sight.Read(view, wall, false).has_value());
    const auto renewed = sight.Refresh(view, 3500);
    REQUIRE(renewed.requests.size() == 1);
    CHECK(renewed.requests.front().check == sent.requests.front().check);
}

TEST_CASE("A report at the timeout can answer another waiting call but cannot revive the first", "[questions][sight]")
{
    const auto view = Party();
    SightCallbacks sight;
    constexpr WaitingStack early{1, 10, 12}, late{2, 20, 12};
    REQUIRE(sight.Wait(early, wall) == ScriptPost::Queued);
    const auto sent = sight.Refresh(view, 0);
    REQUIRE(sent.requests.size() == 1);
    REQUIRE(sight.Refresh(view, 900).results.empty());
    REQUIRE(sight.Wait(late, wall) == ScriptPost::Queued);
    sight.Report(guest, {second, guest, true, true}, {sent.requests.front().check, true, true});
    const auto answer = sight.Refresh(view, 1000);
    REQUIRE(answer.results.size() == 2);
    CHECK_FALSE(answer.results.front().sees);
    CHECK(answer.results.back().sees);
}

TEST_CASE("A viewer changing lives cannot extend a waiting stack's deadline", "[questions][sight]")
{
    auto view = Party();
    SightCallbacks sight;
    REQUIRE_FALSE(sight.Read(view, wall, false).has_value());
    constexpr WaitingStack stack{8, 17, 12};
    REQUIRE(sight.Wait(stack, wall) == ScriptPost::Queued);
    REQUIRE(sight.Refresh(view, 0).requests.size() == 1);
    view.party.back().body.life = LifeId{2};
    CHECK(sight.Refresh(view, 900).results.empty());
    const auto done = sight.Refresh(view, 1000);
    REQUIRE(done.results.size() == 1);
    CHECK(done.results.front().stack == stack);
    CHECK_FALSE(done.results.front().sees);
    CHECK_FALSE(sight.Waiting());
    CHECK(sight.Refresh(view, 2000).results.empty());
    CHECK_FALSE(sight.Read(view, wall, false).has_value());
}

TEST_CASE("A departing camera releases its old answer, its ticket and its wait", "[questions][sight]")
{
    auto view = Party();
    SightCallbacks sight;
    REQUIRE_FALSE(sight.Read(view, wall, false).has_value());
    REQUIRE(sight.Wait({6, 5, 12}, wall) == ScriptPost::Queued);
    auto frame = sight.Refresh(view, 25);
    REQUIRE(frame.requests.size() == 1);
    const auto before = frame.requests.front().check;
    view.party[1].travelling = true;
    frame = sight.Refresh(view, 50);
    REQUIRE(frame.results.size() == 1);
    CHECK_FALSE(frame.results.front().sees);
    CHECK_FALSE(sight.Waiting());
    CHECK(sight.Read(view, wall, false) == false);
    CHECK(sight.Read(view, wall, true) == true);
    view.party[1].travelling = false;
    sight.Report(guest, {second, guest, true, true}, {before, true, true});
    REQUIRE_FALSE(sight.Read(view, wall, false).has_value());
    frame = sight.Refresh(view, 75);
    REQUIRE(frame.requests.size() == 1);
    CHECK(frame.requests.front().check.ticket != before.ticket);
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

TEST_CASE("One camera samples locally and reports the first answer, changes and renewals only", "[questions][sight]")
{
    const SightCheck check{ActionId{47}, second, wall.target};
    SightWatch watch{check};
    REQUIRE(watch.Sample(0));
    REQUIRE(watch.Changed(0, false));
    CHECK_FALSE(watch.Sample(99));
    REQUIRE(watch.Sample(100));
    CHECK_FALSE(watch.Changed(100, false));
    CHECK_FALSE(watch.Changed(200, {})); // No measurement while the player camera is unavailable.
    const auto seen = watch.Changed(300, true);
    REQUIRE(seen);
    CHECK(seen->sees);
    CHECK(seen->check == check);
    CHECK_FALSE(watch.Changed(400, {}));
    const auto lost = watch.Changed(450, false);
    REQUIRE(lost);
    CHECK_FALSE(lost->sees);
    CHECK_FALSE(watch.Changed(500, false));
    CHECK_FALSE(SightIdle(3999, watch.renewed));
    CHECK(SightIdle(4000, watch.renewed));
    watch = SightWatch{{ActionId{48}, second, wall.target}};
    CHECK_FALSE(watch.Changed(10000, {}));
    CHECK_FALSE(SightIdle(10000, watch.renewed));
    CHECK_FALSE(watch.Sample(10050));
    CHECK_FALSE(watch.Changed(10100, {}));
    CHECK(SightIdle(14000, watch.renewed));
    CHECK(watch.Changed(14100, false));
}

TEST_CASE("Two viewers watching thirty steady targets renew once per three seconds", "[questions][sight]")
{
    auto view = Party();
    const ActorLife third{SubjectId{33}, LifeId{3}};
    view.party.push_back({PlayerId{3}, third});
    SightCallbacks sight;
    size_t requests{};
    for (uint64_t now = 0; now < 9000; now += 100)
    {
        for (uint32_t target = 100; target < 130; ++target)
            static_cast<void>(sight.Read(view, {{{}, target}}, false));
        const auto frame = sight.Refresh(view, now);
        requests += frame.requests.size();
        for (const auto& [who, check] : frame.requests)
            sight.Report(who, {check.viewer, who, true, true}, {check, true, false});
    }
    CHECK(requests == 180);
    CHECK(sight.Refresh(view, 12000).requests.empty());
}
