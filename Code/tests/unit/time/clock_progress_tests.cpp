#include <array>
#include <catch2/catch.hpp>
#include <time/rules/Clock.h>
#include <time/rules/Menus.h>
#include <time/rules/Rest.h>

using namespace Coop;

TEST_CASE("A closing rest consumes updates without withdrawing a second time", "[time][wait]")
{
    CHECK(RestMenu::Read(WaitMode::Idle).request);
    CHECK_FALSE(RestMenu::Read(WaitMode::Requested).request);
    CHECK(RestMenu::Read(WaitMode::Opening).pauseSlider);
    const auto closing = RestMenu::Read(WaitMode::Closing);
    CHECK(DecideRestMessage(true, false, true, false, closing) == RestMessageStep::Native);
    CHECK(DecideRestMessage(true, true, false, false, closing) == RestMessageStep::Suppress);
    CHECK(DecideRestMessage(true, false, false, true, RestMenu::Read(WaitMode::Following)) == RestMessageStep::Cancel);
    CHECK(RestStart::Decide(true, false).mode == WaitMode::Manual);
    CHECK(RestStart::Decide(false, false).mode == WaitMode::Following);
    CHECK_FALSE(RestProgress::Decide(130, 150, 10.f));
    CHECK(RestProgress::Decide(130, 0, 10.f)->stop);
    CHECK(RestProgress::Decide(130, 0, 10.f)->delta == 13.f);
    CHECK(RestEnd::Decide(WaitMode::Opening, 0, false, false).hide);
    CHECK_FALSE(RestEnd::Decide(WaitMode::Opening, 130, true, false).interrupt);
    CHECK(RestEnd::Decide(WaitMode::Manual, 130, false, true).interrupt);
}

TEST_CASE("An interruption before the opening is a private refusal and only the same choice closes", "[time][wait]")
{
    RestState rest{ActionId{31}, PlayerId{5}, 11, 1, false, RestPhase::Opening, 3600};
    ClockParty party{{rest.starter, {}}};
    auto tick = CountdownRest(party, rest, false, true, 10, 20, 30, {}, {}, {});
    CHECK(tick.delivery == RestDelivery::Private);
    CHECK(tick.state.phase == RestPhase::Refused);
    CHECK(RestReport(tick.state, 11, rest.starter) == RestReportStep::Refused);
    CHECK_FALSE(CloseRefusal(11, 0));
    CHECK_FALSE(CloseRefusal(11, 12));
    CHECK(CloseRefusal(11, 11));
    CHECK(CancelChoice(rest, 11)->action == RestAction::Cancel);
    CHECK(CancelChoice({}, 11)->action == RestAction::Withdraw);
    CHECK_FALSE(StartRestChoice(true, 11, {}, {1}));
    party.at(rest.starter).ready = true;
    tick = CountdownRest(party, rest, true, false, 10, 20, 30, {}, {}, {});
    CHECK(tick.next == 1030);
    CHECK(tick.delivery == RestDelivery::Broadcast);
    rest = tick.state;
    CHECK(PlayRest(rest, 3600, false, false, false).cancel);
    CHECK_FALSE(PlayRest(rest, 3600, true, false, false).cancel);
    tick = CountdownRest(party, rest, true, false, 30, 1030, 40, RestCounter{3700}, {}, {});
    CHECK(tick.delivery == RestDelivery::Quiet);
    CHECK(tick.since == 30);
    tick = CountdownRest(party, rest, true, true, 30, 1030, 40, RestCounter{3300}, {}, {});
    CHECK(PlayRest(tick.state, 3600, true, false, true).follow);
}

TEST_CASE("Travel advances whole days before commands and only with a running clock", "[time]")
{
    const std::array trips{49.f};
    TimeModel clock;
    const auto plan = HostCalendar(clock, {}, trips, 900);
    CHECK(plan.advances == std::vector<float>{24.f, 24.f, 1.f});
    CHECK(plan.minutes == 900);
    CHECK(HostCalendar(clock, RestState{}, trips, 900).step == CalendarStep::Rest);
    clock.TimeScale = 0;
    CHECK(HostCalendar(clock, {}, trips, 900).step == CalendarStep::Publish);
    CHECK(TravelSheet(100., {}, 1.f) == 100.);
    CHECK(TravelSheet(100., ClockAnchor{}, 1.f) == -80.);
    CHECK(ChangeClockParty(true, RestState{}).sample);
    CHECK(ChangeClockParty(false, RestState{}).interrupt);
    CHECK_FALSE(ChangeClockParty(false, RestState{}).sample);
    CHECK(CalendarSkip::Decide(true, true, 180.f, 20.f).travelHours == 1.f);
    CHECK_FALSE(CalendarSkip::Decide(false, true, 180.f, 20.f).suppress);
    CHECK_FALSE(CalendarSkip::Decide(true, false, 180.f, 20.f).travelHours);
    LocalTime local;
    local.rate = -1;
    CHECK(ObserveClock(local, 1.f, false, true, {}).rate == 1.f);
    CHECK(UpdateGuestClock(true, local, RestState{}, ClockAnchor{}, false, 99, 1, 1, 0).restore);
    CHECK_FALSE(UpdateGuestClock(true, local, RestState{}, ClockAnchor{}, false, 99, 1, 1, 0).project);
}

TEST_CASE("Live menus distinguish neighbouring exterior cells and a missing map model", "[time][menus]")
{
    MenuReference ref;
    CHECK(ref.Observe(13).gone);
    ref.player = ref.target = ref.playerCell = ref.targetCell = ref.sameWorld = true;
    CHECK_FALSE(ref.Observe(13).gone);
    ref.playerInterior = true;
    CHECK(ref.Observe(13).gone);
    CHECK_FALSE(MenuModeOverride(false).has_value());
    CHECK(MenuModeOverride(true) == false);
    CHECK(DecideMapAction(MapAction::PlayerModel, true, false, true) == true);
    CHECK(DecideMapAction(MapAction::Freeze, true, false, false) == false);
    CHECK_FALSE(ConsumeMapUpdate(true, false, true, true));
    CHECK(ConsumeMapUpdate(true, false, true, false));
    CHECK(SkyView::SeedRegion(false, 31) == 31);
    CHECK_FALSE(SkyView::SeedRegion(true, 31));
    CHECK_FALSE(ReceiveWeather(true, 13, 15, 31));
    CHECK_FALSE(WeatherFor({13, 31}, PlayerId{1}, PlayerId{1}, 13));
}
