#include <join/SaveList.h>
#include <catch2/catch.hpp>

using namespace SaveList;

TEST_CASE("The Journal lists every playthrough at the main menu and the loaded one in a game", "[save]")
{
    CHECK(For(true, false) == Limit::kAll);
    CHECK(For(false, false) == Limit::kCurrent);
    CHECK(For(false, true) == Limit::kNothing);
    CHECK(For(true, true) == Limit::kNothing);
}

TEST_CASE("In a game only the current character's saves and row are listed, never Show all", "[save]")
{
    CHECK(Shows(Limit::kAll, 0x0BADF00D, 0x0C0FFEE0));
    CHECK(Shows(Limit::kAll, 0x0BADF00D, kAllCharacters));
    CHECK(Shows(Limit::kCurrent, 0x0BADF00D, 0x0BADF00D));
    CHECK_FALSE(Shows(Limit::kCurrent, 0x0BADF00D, 0x0C0FFEE0));
    CHECK_FALSE(Shows(Limit::kCurrent, 0x0BADF00D, kAllCharacters));
    CHECK_FALSE(Shows(Limit::kNothing, 0x0BADF00D, 0x0BADF00D));
}

TEST_CASE("In a game the list is the current pair's saves, id 0's with the game's modded flag", "[save]")
{
    CHECK(CurrentFilter(0x0BADF00D, true, false, 0).Id == 0x0BADF00D);
    CHECK(CurrentFilter(0x0BADF00D, true, false, 0).Flags == 6u); // a loaded {id, 1}, the game now unmodded
    CHECK(CurrentFilter(0x0BADF00D, false, true, 0).Flags == 2u);
    CHECK(CurrentFilter(0, false, true, 0).Flags == 6u); // a coc boot: {0, 0} in a modded game
    CHECK(CurrentFilter(0, true, false, 7).Flags == 3u);
}
