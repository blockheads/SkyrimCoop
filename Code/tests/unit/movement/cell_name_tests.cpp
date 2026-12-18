#include <Values/ActorMotion.h>
#include <catch2/catch.hpp>
#include <movement/rules/Motion.h>
using namespace Coop;

TEST_CASE("A cell is named by its plugin form, its generated grid or its worldspace's sky", "[copy-clock][cells]")
{
    constexpr uint32_t tamriel = 0x3c;
    // A plugin cell keeps its own number, sky flag or not.
    CHECK(NameCell({0x9747, tamriel, true, 14, -13}) == SubjectId{0x9747});
    // A generated exterior cell carries its worldspace and grid: each game's own number differs.
    CHECK(NameCell({0xff000123, tamriel, true, 14, -13}) == GeneratedCell(tamriel, 14, -13));
    // The sky cell (20543) has no grid set, which read as (0,0): it is named by its worldspace alone.
    const auto sky = NameCell({0xff000a15, tamriel, true, 0, 0, true});
    CHECK(sky == SkyCell(tamriel));
    CHECK(sky != GeneratedCell(tamriel, 0, 0));
    CHECK(IsSkyCell(sky));
    CHECK_FALSE(IsSkyCell(GeneratedCell(tamriel, 0, 0)));
    CHECK_FALSE(IsSkyCell(SubjectId{0x9747}));
    // The worldspace stays in the upper half for code that reads it from the key.
    CHECK(static_cast<uint64_t>(sky) >> 32 == tamriel);
    // A generated cell without a grid, and a temporary worldspace, name nothing.
    CHECK(NameCell({0xff000123, tamriel}) == SubjectId{});
    CHECK(SkyCell(0xff000001) == SubjectId{});
}

TEST_CASE("The sky key is never a grid cell", "[copy-clock][cells]")
{
    CHECK(GeneratedCell(0x3c, INT16_MIN, INT16_MIN) == SubjectId{});
    CHECK(GeneratedCell(0x3c, INT16_MIN + 1, INT16_MIN + 1) != SubjectId{});
    CHECK(GeneratedCell(0x3c, -1, -1) != SkyCell(0x3c));
}

TEST_CASE("A copy that took off or landed has changed cell", "[copy-clock][cells]")
{
    const Location grid{SubjectId{0x9727}, 62096, -45274, 36645};
    auto flying = grid;
    flying.cell = SkyCell(0x3c);
    CHECK_FALSE(Reached(flying, grid));
    CHECK(Reached(flying, flying));
}
