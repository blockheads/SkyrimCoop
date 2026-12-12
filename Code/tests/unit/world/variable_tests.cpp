#include <array>
#include <catch2/catch.hpp>
#include <limits>
#include <world/rules/Variables.h>

using namespace Coop;

TEST_CASE("A set instruction marks only the global it assigns", "[world][globals]")
{
    constexpr std::array<uint8_t, 4> code{0, 'G', 0x34, 0x12};
    CHECK(GlobalTarget(code, 0x15, 1, false, false) == 0x1234);
    CHECK_FALSE(GlobalTarget(code, 0x15, 1, true, false));
    CHECK_FALSE(GlobalTarget(code, 0x15, 1, false, true));
    CHECK_FALSE(GlobalTarget(code, 0x10, 1, false, false));
    CHECK_FALSE(GlobalTarget(code, 0x15, 0, false, false));
    CHECK_FALSE(GlobalTarget(code, 0x15, 3, false, false));
    CHECK_FALSE(GlobalTarget(code, 0x15, UINT32_MAX, false, false));
    CHECK_FALSE(GlobalTarget(std::array<uint8_t, 3>{'G', 0, 0x80}, 0x15, 0, false, false));
    CHECK_FALSE(GlobalTarget(std::array<uint8_t, 3>{'G', 0, 0}, 0x15, 0, false, false));
}

TEST_CASE("Counter growth preserves the installed defaults, saved IDs and the first learned slots",
          "[world][globals][req:party/each-players-own:R9]")
{
    CounterIds ids;
    for (uint32_t i = 0; i < 1024; ++i)
        static_cast<void>(ids.Learn(0x11001000 + i));
    CHECK(ids.forms.size() == 256);
    CHECK(ids.overflow);
    CHECK_FALSE(ids.Learn(0x11001000));
    CHECK_FALSE(ids.Learn(0x11001000 + 256));
    const std::array<uint32_t, 2> defaults{0x2006938, 0x2006939};
    ids.Seed(defaults, {{0xfe001234, 6.f}, {0xfe001235, 8.f}});
    REQUIRE(ids.forms.size() == 256);
    CHECK(ids.forms.contains(defaults[0]));
    CHECK(ids.forms.contains(defaults[1]));
    CHECK(ids.forms.contains(0xfe001234));
    CHECK(ids.forms.contains(0xfe001235));
    CHECK(ids.forms.contains(0x11001000));
    const auto full = ids.forms;
    ids.Seed(defaults, {{0xfe001234, 6.f}, {0xfe001235, 8.f}});
    CHECK(ids.forms == full);
    CHECK_FALSE(ids.Learn(0xfe001236));
    CHECK(ids.forms == full);
}

TEST_CASE("A first personal write learns even an unchanged counter, later writes signal only changes",
          "[world][globals][req:party/each-players-own:R9]")
{
    GlobalReading counter{.form = 0xfe0aa801, .value = 8.f, .personal = true};
    CHECK(counter.Progress(false, 8.f));
    CHECK_FALSE(counter.Progress(true, 8.f));
    counter.personal = false;
    CHECK(counter.Progress(true, 2.f));
    CHECK_FALSE(counter.Progress(false, 2.f));
    counter.personal = true;
    counter.calendar = true;
    CHECK_FALSE(counter.Progress(false, 2.f));
    counter.calendar = false;
    counter.constant = true;
    CHECK_FALSE(counter.Progress(false, 2.f));
    counter.constant = false;
    counter.form = 0xff001234;
    CHECK_FALSE(counter.Progress(false, 2.f));
}

TEST_CASE("A world counter keeps exact float bits and never includes personal or clock state",
          "[world][globals][req:party/each-players-own:R9]")
{
    GlobalReading counter{0xfe011823, -0.f};
    CHECK(counter.Shared());
    CHECK(counter.Changed(0.f));
    counter.value = std::numeric_limits<float>::quiet_NaN();
    CHECK_FALSE(counter.Changed(counter.value));
    counter.form = 0xff001234;
    CHECK_FALSE(counter.Shared());
    CHECK_FALSE(GlobalReading{.form = 4, .constant = true}.Shared());
    CHECK_FALSE(GlobalReading{.form = 5, .calendar = true}.Shared());
    CHECK_FALSE(GlobalReading{.form = 6, .personal = true}.Shared());
    CHECK(GlobalReading::CharacterCounter("PlayerIsVampire", false));
    CHECK_FALSE(GlobalReading::CharacterCounter("ReplacementPerkPool", true));
    CHECK_FALSE(GlobalReading::CharacterCounter("PlayerIsVampire", true));
    CHECK_FALSE(GlobalReading::CharacterCounter("WWUnrelentingForce", false));
    CHECK_FALSE(GlobalReading::CharacterCounter("DLC1PlayingVampireLine", false));
}

TEST_CASE("A guest can change only an available beast point pool by a whole point delta",
          "[globals][req:party/each-players-own:E4]")
{
    GlobalReading points{.form = 8, .value = 2, .beastPoints = true};
    CHECK(BeastTotal(points, -2) == 0.f);
    CHECK(BeastTotal(points, 1) == 3.f);
    CHECK_FALSE(BeastTotal(points, -3));
    CHECK_FALSE(BeastTotal(points, .5f));
    CHECK_FALSE(BeastTotal(points, std::numeric_limits<float>::infinity()));
    points.beastPoints = false;
    CHECK_FALSE(BeastTotal(points, 1));
}
