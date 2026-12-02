// Lock row rule: ExtraLock is needed whenever locked or carrying a nonzero lock level (sync/world/LockRow.h).
#include <catch2/catch.hpp>

#include <world/LockRow.h>

TEST_CASE("Unlocked references with a lock level still need ExtraLock", "[world_state][lock]")
{
    CHECK_FALSE(LockRow::NeedsExtraLock(false, 0));
    CHECK(LockRow::NeedsExtraLock(true, 0));
    CHECK(LockRow::NeedsExtraLock(false, 25));
    CHECK(LockRow::NeedsExtraLock(true, 25));
}
