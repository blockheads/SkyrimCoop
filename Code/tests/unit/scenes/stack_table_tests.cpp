#include <array>
#include <ChainedLookup.h>
#include <catch2/catch.hpp>

TEST_CASE("A latent reply checks the exact stack even when its bucket is shared",
          "[messages][req:party/who-the-player-is:E6]")
{
    struct Entry
    {
        uint32_t key{};
        int* value{};
        Entry* next{};
    };
    std::array<Entry, 4> rows{};
    Entry end{};
    const auto find = [&](uint32_t aKey, uint32_t aHash) {
        return Coop::FindInBucket(rows.data(), 4, &end, aKey, aHash);
    };
    CHECK_FALSE(find(42, 5));
    int previous{};
    int waiting{};
    rows[1] = {9, &previous, &rows[3]};
    rows[3] = {42, &waiting, &end};
    REQUIRE(find(42, 5));
    CHECK(find(42, 5)->value == &waiting);
    CHECK_FALSE(find(10, 5));

    // An erased slot can still contain the id and value.
    rows[3].next = nullptr;
    CHECK_FALSE(find(42, 5));
    CHECK_FALSE(find(42, 3));
    rows[3].next = &rows[1];
    CHECK_FALSE(find(10, 5));
}
