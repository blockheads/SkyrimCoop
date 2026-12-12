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
    CHECK(GlobalReading::CharacterCounter("ReplacementPerkPool", true));
    CHECK_FALSE(GlobalReading::CharacterCounter("WWUnrelentingForce", false));
    CHECK_FALSE(GlobalReading::CharacterCounter("DLC1PlayingVampireLine", false));
}
