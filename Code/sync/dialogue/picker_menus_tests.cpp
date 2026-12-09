#include <catch2/catch.hpp>

#include <dialogue/PickerMenus.h>

using Step = PickerMenus::Step;
using Do = PickerMenus::Do;

namespace
{
const PickerMenus::Clock::time_point kStart{};
ScriptCall Trade(uint32_t aFollower)
{
    return {
        .Class = "Actor", .Function = "OpenInventory", .Self = ScriptForm{.SessionId = aFollower}, .Arguments = {true}};
}
} // namespace

TEST_CASE("A picker's menu waits for its dialogue menu to close, then opens", "[dialogue][picker-menus]")
{
    PickerMenus menus;
    CHECK(menus.Arrived(Trade(7), true, kStart) == Do::kSuspend);
    CHECK(menus.Current() == Step::kHolding);
    CHECK(menus.DialogueMenu(true) == Do::kNothing); // fading out
    CHECK(menus.Menu("Cursor Menu", false, true) == Do::kNothing);
    CHECK(menus.DialogueMenu(false) == Do::kRun);
    CHECK(menus.Current() == Step::kOpening);
    CHECK(menus.Menu("Cursor Menu", true, true) == Do::kNothing);
    CHECK(menus.Menu("ContainerMenu", true, true) == Do::kNothing);
    CHECK(menus.Current() == Step::kOpen);
    CHECK(menus.Tick(kStart + std::chrono::minutes(1)) == Do::kNothing); // open: no give-up
    CHECK(menus.Menu("BarterMenu", false, true) == Do::kNothing);
    CHECK(menus.Menu("ContainerMenu", false, true) == Do::kRelease);
    CHECK(menus.Current() == Step::kIdle);
    CHECK(menus.Call() == Trade(7)); // the reference to free
}

TEST_CASE("A picker's menu with no dialogue menu open runs at once", "[dialogue][picker-menus]")
{
    PickerMenus menus;
    CHECK(menus.Arrived(Trade(7), false, kStart) == Do::kRun);
    CHECK(menus.Current() == Step::kOpening);
}

TEST_CASE("A picker's menu that never opens is given up and its reference freed", "[dialogue][picker-menus]")
{
    PickerMenus menus;
    SECTION("its dialogue menu never closes")
    {
        CHECK(menus.Arrived(Trade(7), true, kStart) == Do::kSuspend);
    }
    SECTION("its call opened nothing")
    {
        CHECK(menus.Arrived(Trade(7), false, kStart) == Do::kRun);
    }
    CHECK(menus.Tick(kStart + PickerMenus::kGiveUp - std::chrono::milliseconds(1)) == Do::kNothing);
    CHECK(menus.Tick(kStart + PickerMenus::kGiveUp) == Do::kRelease);
    CHECK(menus.Current() == Step::kIdle);
    CHECK(menus.Tick(kStart + std::chrono::minutes(1)) == Do::kNothing);
}

TEST_CASE("A picker's call that does not run frees its reference", "[dialogue][picker-menus]")
{
    PickerMenus menus;
    CHECK(menus.Arrived(Trade(7), false, kStart) == Do::kRun);
    CHECK(menus.Failed() == Do::kRelease);
    CHECK(menus.Failed() == Do::kNothing);
}

TEST_CASE("A second picker's call while one is under way is refused", "[dialogue][picker-menus]")
{
    PickerMenus menus;
    CHECK(menus.Arrived(Trade(7), true, kStart) == Do::kSuspend);
    CHECK(menus.Arrived(Trade(8), true, kStart) == Do::kRefuse);
    CHECK(menus.Call() == Trade(7));
    CHECK(menus.DialogueMenu(false) == Do::kRun);
    CHECK(menus.Arrived(Trade(8), false, kStart) == Do::kRefuse);
}

TEST_CASE("A menu this game's own script opens over the conversation suspends it until it closes",
          "[dialogue][picker-menus]")
{
    PickerMenus menus;
    CHECK(menus.Menu("ContainerMenu", true, false) == Do::kNothing); // a chest, no conversation
    CHECK(menus.Current() == Step::kIdle);
    CHECK(menus.Menu("ContainerMenu", false, false) == Do::kNothing);
    CHECK(menus.Menu("BarterMenu", true, true) == Do::kSuspend);
    CHECK(menus.Current() == Step::kOpenHere);
    CHECK(menus.Arrived(Trade(7), false, kStart) == Do::kRefuse);
    CHECK(menus.Menu("BarterMenu", false, true) == Do::kResume);
    CHECK(menus.Current() == Step::kIdle);
}

TEST_CASE("Offline, a picker's menu is forgotten", "[dialogue][picker-menus]")
{
    PickerMenus menus;
    CHECK(menus.Arrived(Trade(7), true, kStart) == Do::kSuspend);
    menus.Forget();
    CHECK(menus.Current() == Step::kIdle);
    CHECK(menus.Tick(kStart + std::chrono::minutes(1)) == Do::kNothing);
}
