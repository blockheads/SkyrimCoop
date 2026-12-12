#include "../../../engine/BSCore/BSTHashMap.h"
#include <catch2/catch.hpp>

TEST_CASE("A latent reply checks the exact stack even when its bucket is shared",
          "[messages][req:party/who-the-player-is:E6]")
{
    using Table = creation::BSTHashMapOfIds;
    Table stacks{};
    REQUIRE_FALSE(stacks.Find(42, 5));

    Table::Entry end{};
    Table::Entry rows[4]{};
    int previous{};
    int waiting{};
    stacks.capacity = 4;
    stacks.entries = rows;
    stacks.sentinel = &end;
    rows[1] = {9, &previous, &rows[3]};
    rows[3] = {42, &waiting, &end};
    REQUIRE(stacks.Find(42, 5));
    CHECK(stacks.Find(42, 5)->value == &waiting);
    CHECK_FALSE(stacks.Find(10, 5));

    // An erased slot can still contain the id and value.
    rows[3].next = nullptr;
    CHECK_FALSE(stacks.Find(42, 5));
    CHECK_FALSE(stacks.Find(42, 3));
}
