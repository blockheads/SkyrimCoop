#include <array>
#include <catch2/catch.hpp>
#include <limits>
#include <string_view>
#include <time/rules/Clock.h>
#include <time/rules/Menus.h>
#include <time/rules/Rest.h>

using namespace Coop;

namespace
{
constexpr PlayerId host{11}, guest{22}, other{33};
constexpr RestState nap{ActionId{19}, guest, 3, 2, true, RestPhase::Opening, 7200, {}};
} // namespace

TEST_CASE("Only the initiator's choice and the party's combat admit a rest", "[time][wait][req:features/time:R1]")
{
    ClockParty party{{host, {}}, {guest, {}}, {other, {}}};
    const RestInput start{RestAction::Start, 3, 24, true};
    CHECK(DecideRest(party, nullptr, guest, start, {}).action == RestDecision::Open);
    CHECK(DecideRest(party, &nap, host, start, {}).action == RestDecision::Refuse);
    CHECK(DecideRest(party, nullptr, guest, {RestAction::Start, 4, 25}, {}).action == RestDecision::Refuse);
    CHECK_FALSE(ValidHours(1.5));
    for (const auto hours : {0u, 25u, 0xffffffffu})
        CHECK(DecideRest(party, nullptr, guest, {RestAction::Start, 1, hours}, {}).action == RestDecision::Refuse);
    CHECK(DecideRest(party, &nap, host, {RestAction::Ready, 19}, {}).action == RestDecision::Ready);
    CHECK(DecideRest(party, &nap, guest, {RestAction::Ready, 18}, {}).action == RestDecision::Ignore);
    CHECK_FALSE(ValidHours(std::numeric_limits<double>::quiet_NaN()));
    const std::array actors{RestActor{other, {SubjectId{20}, LifeId{1}}, true}};
    party[other].localCombat = actors.front().body;
    CHECK(DecideRest(party, nullptr, guest, start, actors).action == RestDecision::Refuse);
    CHECK(NextRest(party, nap, 0, false, actors).phase == RestPhase::Finished);
    party[other].localCombat = {};
    party[host].ready = true;
    CHECK(NextRest(party, nap, 100, false, {}).phase == RestPhase::Opening);
    party[host].ready = false;
    CHECK(NextRest(party, nap, 2000, false, {}).phase == RestPhase::Running);
    CHECK_FALSE(DriveRest({7200, true}, 999, 1000, false));
    CHECK(DriveRest({7200, true}, 1000, 1000, false));
    CHECK_FALSE(DriveRest({7200, true}, 1000, 1000, true));
    CHECK_FALSE(DriveRest({7200, false}, 1000, 1000, false));
    CHECK_FALSE(DriveRest({0, true}, 1000, 1000, false));
    CHECK(NextStepAt(1000, 6300, 5400) == 1000);
    CHECK(NextStepAt(1000, 3900, 3300) == 2000);
    CHECK(NextRest(party, nap, 15000, false, {}).phase == RestPhase::Running);
    auto running = nap;
    running.phase = RestPhase::Running;
    CHECK(NextRest(party, running, 15000, false, {}).phase == RestPhase::Finished);
    CHECK(DecideRest(party, &running, guest, {RestAction::Ready, 19}, {}).action == RestDecision::Ignore);
    CHECK(DecideRest(party, &nap, host, {RestAction::Withdraw, 3}, {}).action == RestDecision::Ignore);
    CHECK(DecideRest(party, &nap, guest, {RestAction::Withdraw, 3}, {}).action == RestDecision::Interrupt);
    CHECK(DecideRest(party, &nap, other, {RestAction::Cancel, 19}, {}).action == RestDecision::Interrupt);
    CHECK(DecideRest(party, &nap, other, {RestAction::Cancel, 18}, {}).action == RestDecision::Ignore);
    party[guest].choice = 3;
    CHECK(DecideRest(party, nullptr, guest, start, {}).action == RestDecision::Ignore);
}

TEST_CASE("Only living players in the current fight can prevent the party from resting",
          "[time][wait][party-combat][rest-refusal][req:features/time:R1][req:party/the-partys:R7]"
          "[req:general/own-game-first:R2][req:features/tools:R2]")
{
    ClockParty party{{host, {}}, {guest, {}}, {other, {}}};
    const RestInput start{RestAction::Start, 3, 2, true};
    std::array actors{RestActor{other, {SubjectId{20}, LifeId{1}}, true, true}};
    const auto answer = DecideRest(party, nullptr, guest, start, actors);
    CHECK(answer.action == RestDecision::Refuse);
    CHECK(answer.refusal.find("combat") != std::string_view::npos);
    const auto opening = NextRest(party, nap, 2000, false, actors);
    CHECK(opening.phase == RestPhase::Finished);
    CHECK(opening.refusal == answer.refusal);
    CHECK(NextRest(party, nap, 2000, true, actors).refusal.empty());
    auto running = nap;
    running.phase = RestPhase::Running;
    CHECK(NextRest(party, running, 1000, false, actors).phase == RestPhase::Running);
    CHECK(NextRest(party, running, 1000, false, actors).refusal.empty());

    auto& actor = actors.front();
    party[other].localCombat = actor.body;
    actor.alive = false;
    CHECK(DecideRest(party, nullptr, guest, start, actors).action == RestDecision::Open);
    actor = {other, {SubjectId{20}, LifeId{2}}, true};
    CHECK(NextRest(party, nap, 2000, false, actors).phase == RestPhase::Running);
    party[other].localCombat = actor.body;
    CHECK(DecideRest(party, nullptr, guest, start, actors).refusal == answer.refusal);
}

TEST_CASE("Rest refusals distinguish a competing choice from invalid hours and ignore repeats",
          "[time][wait][rest-refusal][req:features/time:R1][req:general/own-game-first:R2][req:features/tools:R2]")
{
    ClockParty party{{host, {}}, {guest, {}}};
    const RestInput start{RestAction::Start, 1, 2};
    CHECK(DecideRest(party, &nap, host, start, {}).refusal.find("already") != std::string_view::npos);
    const auto invalid = DecideRest(party, nullptr, host, {RestAction::Start, 1, 25}, {});
    CHECK(invalid.refusal.find("hours") != std::string_view::npos);
    party[host].choice = start.id;
    const auto repeated = DecideRest(party, &nap, host, start, {});
    CHECK(repeated.action == RestDecision::Ignore);
    CHECK(repeated.refusal.empty());
}

TEST_CASE("A terminal sleep update catches up exactly the seconds already counted", "[time][wait][party-rest]")
{
    auto end = nap;
    end.phase = RestPhase::Finished;
    end.remaining = 5700;
    CHECK(AcceptRest(&nap, end));
    CHECK(FollowRest(end, 7200));
    CHECK_FALSE(FollowRest(end, 5700));
    CHECK_FALSE(AcceptRest(nullptr, end));
    end.remaining = 7201;
    CHECK_FALSE(AcceptRest(&nap, end));
    end.remaining = 0;
    end.id = ActionId{20};
    CHECK_FALSE(AcceptRest(&nap, end));
}

TEST_CASE("An actor's clock follows process seconds through a pause, a reset and a rest",
          "[time][records][own-state][req:features/session:R2][req:features/time:R1]")
{
    LocalTime local{TimeModel{20, 5, 201, 1, 1, 12}};
    local.processSeconds = 501.25f;
    CHECK(SkippedSeconds(2.75f * 3600, 20) == 495);
    CHECK(SkippedSeconds(900, 0) == 0);
    CHECK(ActorSeconds({}, local) == 0);
    CHECK(ActorSeconds(501.25f, local) == 0);
    CHECK(ActorSeconds(500.f, local) == 1.25f);
    local.processSeconds = 0;
    CHECK(ActorSeconds(99999.f, local) == 0);
    // The process clock resets above 100000, but Skyrim explicitly advances the actor by this wait step.
    CHECK(ActorSeconds(99999.f, local, 900) == 45);
    local.processSeconds = 45;
    CHECK(ActorSeconds(0.f, local, 900) == 45);
    CHECK(ActorSeconds(45.f, local, 900) == 0);
    local.processSeconds = std::numeric_limits<float>::infinity();
    CHECK(ActorSeconds(45.f, local) == 0);
    local.processSeconds.reset();
    CHECK(ActorSeconds(45.f, local) == 0);
}

TEST_CASE("Clock anchors bound prediction, midnight, travel and rate inputs", "[time][world][travel]")
{
    ClockAnchor anchor{{3600, 23.5f, 201, 11, 31, 92}, 77, .25f};
    const auto next = ProjectClock(anchor, 1077, .25f);
    CHECK(next.Time == 23.75f);
    CHECK_FALSE(SendClock(anchor, next, 1077, .25f));
    CHECK(SendClock(anchor, next, 1077, .5f));
    const ClockAnchor idle{{60, 1, 201, 11, 31, 92}, 0};
    const auto later = ProjectClock(idle, 60000, 1.f);
    CHECK(later.Time == 2.f);
    CHECK_FALSE(SendClock(idle, ProjectClock(idle, 9999, 1.f), 9999, 1.f));
    CHECK(SendClock(idle, ProjectClock(idle, 10000, 1.f), 10000, 1.f));
    CHECK(ProjectClock(anchor, 1077, 1.f).Time == 24);
    CHECK(SendClock(anchor, {3600, .4f, 202, 0, 1, 93}, 1077, 1.f));
    CHECK(HoursUntil(23.5f, 30) == 1.f);
    CHECK(HoursUntil(11, 1440) == 0);
    CHECK(AdvanceTrip(host, guest, 1, 2, 3.f));
    CHECK_FALSE(AdvanceTrip(host, guest, 2, 2, 3.f));
    CHECK_FALSE(AdvanceTrip(host, host, 1, 2, 3.f));
    CHECK_FALSE(AdvanceTrip(host, guest, 1, 2, std::numeric_limits<float>::infinity()));
    for (const float bad : {0.f, -1.f, 745.f, std::numeric_limits<float>::quiet_NaN()})
        CHECK_FALSE(AdvanceTrip(host, guest, 1, 2, bad));
    CHECK_FALSE(ValidRate(0));
    CHECK_FALSE(ValidRate(std::numeric_limits<float>::quiet_NaN()));
    CHECK_FALSE(StaticWeatherForm(0xff010001));
    CHECK_FALSE(StaticWeatherForm(0xa6858));
    CHECK(StaticWeatherForm(0xfe001033));
}

TEST_CASE("A game's own clock rate comes back when the others' slowdown ends", "[time][req:features/time:R3]")
{
    CHECK(ClockRate(OwnRate(1), .8f) == .8f);
    CHECK(ClockRate(OwnRate(1), 1) == 1);
    CHECK(ClockRate(OwnRate(.5f), .8f) == .5f);
    CHECK(ClockRate(OwnRate(.5f), 1) == .5f);
    for (const float bad : {20.263519f, 0.f, -1.f, std::numeric_limits<float>::quiet_NaN()})
    {
        CHECK(ClockRate(OwnRate(bad), .8f) == .8f);
        CHECK(ClockRate(OwnRate(bad), 1) == 1);
    }
}

TEST_CASE("The others' slowdown holds only while playing",
          "[time][req:features/time:R3]")
{
    const auto answers = [](float aRequested, bool aPlaying, float aOthers, float aApplied) {
        CHECK(AnswerRate(aRequested, aPlaying, aOthers) == aApplied);
    };
    answers(1, true, 1, 1);
    answers(1, true, .8f, .8f);
    answers(.5f, true, .8f, .5f);
    answers(.8f, true, 1, .8f);
    // A load, with the old world's limit still set.
    answers(1, false, .8f, 1);
    answers(.8f, false, 1, .8f);
    answers(.8f, false, .5f, .8f);
}

TEST_CASE("Personal menus run only in party play and looting a corpse stays possible", "[menus][req:features/time:R2]")
{
    for (const auto* name : {"Journal Menu", "Lockpicking Menu", "Book Menu", "Crafting Menu", "Console",
                             "ContainerMenu", "BarterMenu", "InventoryMenu", "FavoritesMenu", "mapmenu",
                             "StatsMenu", "MagicMenu", "Training Menu", "Sleep/Wait Menu"})
    {
        CHECK(SessionFlags(name, kPauseFlags | 2, true) == 2);
        CHECK(SessionFlags(name, kPauseFlags | 2, false) == (kPauseFlags | 2));
    }
    for (const auto* name : {"LevelUp Menu", "RaceSex Menu", "A mod's extra menu"})
        CHECK(SessionFlags(name, kPauseFlags | 2, true) == 2);
    for (const auto* name : {"Main Menu", "loading menu", "Fader Menu", "Mist Menu", "LoadWaitSpinner", ""})
        CHECK(SessionFlags(name, kPauseFlags, true) == kPauseFlags);
    CHECK(SessionFlags("Sleep/Wait Menu", kPauseFlags, true, true) == kPauseFlags);
    CHECK(SessionFlags("RaceSex Menu", kPauseFlags, true, true) == 0);
    CHECK_FALSE(CloseWindow({{1, false, true}, 10}, {1, false, true, 200}));
    CHECK(CloseWindow({{1}, 10}, {1, false, true, 200}));
    CHECK(CloseWindow({{1}, 10}, {1, true}));
    CHECK_FALSE(CloseWindow({{1}, 10}, {1, false, false, 400}));
    CHECK(CloseWindow({{1}, 10}, {1, false, false, 401}));
    CHECK(CloseWindow({{1}, 10}, {2, false, false, 10}));
    const MenuWatch far{{1, false, false, 600}, 450};
    CHECK_FALSE(CloseWindow(far, {1, false, false, 550}));
    CHECK(CloseWindow(far, {1, false, false, 551}));
}

TEST_CASE("A live race menu's sliders are filled once, outside the frame's jobs", "[menus]")
{
    // Skyrim fills a live race menu's sliders only outside the frame's jobs.
    CHECK(FillSliders(true, true, false));
    CHECK_FALSE(FillSliders(false, true, false)); // a pausing menu gets them from Skyrim
    CHECK_FALSE(FillSliders(true, false, false)); // once
    CHECK_FALSE(FillSliders(true, true, true));   // Skyrim holds them back itself
}

TEST_CASE("A player's keys reach the Sleep/Wait menu that does not pause the party",
          "[menus][req:features/time:R1][req:features/time:R2]")
{
    const bool counting = GENERATE(false, true);
    const bool held = GENERATE(false, true);
    // 52486 passes a key on only from the main thread, and an unpaused menu gets its messages on the UI's job.
    CHECK(AnswerRest(RestMessage::Key, counting, held) == RestAnswer::Movie);
    CHECK(AnswerRest(RestMessage::Other, counting, held) == RestAnswer::Native);
    CHECK(AnswerRest(RestMessage::Update, counting, held) == (held ? RestAnswer::Drop : RestAnswer::Native));
    CHECK(AnswerRest(RestMessage::Hide, counting, held) == (counting ? RestAnswer::Cancel : RestAnswer::Native));
}

TEST_CASE("A region falls back to the shown sky and a held fade needs no restart",
          "[time][weather][req:general/same-on-every-game:E1]")
{
    CHECK_FALSE(UseRegionWeather({11, 101}, 0));
    CHECK_FALSE(UseRegionWeather({11, 101}, 11));
    CHECK_FALSE(UseRegionWeather({0, 101, 0, 101}, 22));
    CHECK_FALSE(UseRegionWeather({11, 101, 101}, 22));
    CHECK(UseRegionWeather({11, 101}, 22));
    CHECK(RegionalSky(0, 101) == 101);
    CHECK(RegionalSky(303, 101) == 303);
    CHECK(FadeWeather({11, 101}, 101));
    CHECK_FALSE(FadeWeather({11, 101, 303}, 303));
    CHECK_FALSE(FadeWeather({11, 0xa6858}, 303));
}

TEST_CASE("The host names only a valid time or one known weather preset",
          "[time][weather][dev-commands][req:features/tools:R2][req:features/tools:R6]")
{
    CHECK(DescribeTimeCommand(0, 0) == "/settime 0 0");
    CHECK(DescribeTimeCommand(1439, 0) == "/settime 23 59");
    CHECK(DescribeTimeCommand(1440, 0).empty());
    CHECK(DescribeTimeCommand(0, 0xc8220) == "/weather storm");
    CHECK(DescribeTimeCommand(0, 0x14).empty());
    CHECK(DescribeTimeCommand(90, 0x14).empty());
    CHECK(DescribeTimeCommand(90, 0xc8220).empty());
}
