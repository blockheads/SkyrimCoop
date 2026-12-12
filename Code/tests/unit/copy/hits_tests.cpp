#include <copy/Hits.h>
#include <catch2/catch.hpp>

TEST_CASE("A hit on a copy in its kill move by its recorded killer is the kill move's blow", "[copy][kill-move]")
{
    CHECK(CopyHits::IsKillMoveBlow(true, 0x14, 0x14));
    CHECK_FALSE(CopyHits::IsKillMoveBlow(false, 0x14, 0x14));  // out of its kill move: a plain hit
    CHECK_FALSE(CopyHits::IsKillMoveBlow(true, 0x14, 0x2000)); // a third party's hit still forwards
    CHECK_FALSE(CopyHits::IsKillMoveBlow(true, 0, 0x14));      // no killer recorded
    CHECK_FALSE(CopyHits::IsKillMoveBlow(true, 0, 0));         // no hitter (world hit)
}
