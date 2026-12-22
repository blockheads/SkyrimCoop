#include <catch2/catch.hpp>
#include <movement/MovementTypes.h>
using namespace Coop;

namespace
{
constexpr uint32_t cTamriel = 0x3c;
} // namespace

TEST_CASE("A position's exterior grid rounds down at 4096 units a cell", "[cells]")
{
    CHECK(GridOf(0.f, 0.f) == Grid{0, 0});
    CHECK(GridOf(4095.9f, 4096.f) == Grid{0, 1});
    CHECK(GridOf(-0.5f, -4096.f) == Grid{-1, -1});
    CHECK(GridOf(-4096.5f, 60417.f) == Grid{-2, 14});
    CHECK(GridOf(32767.f * 4096.f, 0.f) == Grid{32767, 0});
    // Past what a cell key packs, or not a number: no grid.
    CHECK_FALSE(GridOf(32768.f * 4096.f, 0.f));
    CHECK_FALSE(GridOf(0.f, -32769.f * 4096.f));
    CHECK_FALSE(GridOf(std::nanf(""), 0.f));
}

TEST_CASE("A cell is named by its plugin form or its generated grid", "[cells]")
{
    CHECK(NameCell({0x9747, cTamriel, Grid{14, -13}}) == SubjectId{0x9747});
    // A generated exterior cell carries its worldspace and grid: each game's own number differs.
    CHECK(NameCell({0xff000123, cTamriel, Grid{14, -13}}) == GeneratedCell(cTamriel, 14, -13));
    CHECK(NameCell({0xff000123, cTamriel}) == SubjectId{});
}

TEST_CASE("A body in its worldspace's sky cell is named by the grid cell under it", "[cells]")
{
    // The sky cell (20543) is a generated cell whose grid is never set, so it reads (0,0).
    const CellName sky{0xff000a15, cTamriel, Grid{0, 0}};
    // The game has that grid's cell from its plugin: its form, as for a body standing there.
    const CellName plugin{0x9747, cTamriel, Grid{14, -13}};
    CHECK(NamePlace(sky, true, &plugin, 60417.f, -49773.f) == SubjectId{0x9747});
    // A generated cell under it: the generated key.
    const CellName generated{0xff000c00, cTamriel, Grid{14, -13}};
    CHECK(NamePlace(sky, true, &generated, 60417.f, -49773.f) == GeneratedCell(cTamriel, 14, -13));
    // No cell there in this game's map yet: the generated key of the grid, never (0,0).
    CHECK(NamePlace(sky, true, nullptr, 60417.f, -49773.f) == GeneratedCell(cTamriel, 14, -13));
    CHECK(NamePlace(sky, true, nullptr, 60417.f, -49773.f) != GeneratedCell(cTamriel, 0, 0));
    // Crossing a border in flight changes the name as on the ground.
    CHECK(NamePlace(sky, true, nullptr, 61440.f, -49773.f) == GeneratedCell(cTamriel, 15, -13));
    CHECK(NamePlace(sky, true, nullptr, 61439.f, -49152.f) == GeneratedCell(cTamriel, 14, -12));
    // A position past the packed grid has no name.
    CHECK(NamePlace(sky, true, nullptr, 1e12f, 0.f) == SubjectId{});
}

TEST_CASE("A body outside a sky cell is named by its own cell", "[cells]")
{
    const CellName plugin{0x9747, cTamriel, Grid{14, -13}};
    CHECK(NamePlace(plugin, false, nullptr, 60417.f, -49773.f) == SubjectId{0x9747});
    const CellName generated{0xff000123, cTamriel, Grid{14, -13}};
    CHECK(NamePlace(generated, false, nullptr, 60417.f, -49773.f) == GeneratedCell(cTamriel, 14, -13));
    const CellName interior{0x3c0f1, 0};
    CHECK(NamePlace(interior, false, nullptr, 0.f, 0.f) == SubjectId{0x3c0f1});
}
