#include <catch2/catch.hpp>
#include <copy/Retirements.h>

TEST_CASE("A failed actor deletion cannot block another actor or retry forever", "[copies][load]")
{
    Coop::Retirements<int> pending;
    pending.Defer(1);
    pending.Defer(2);
    int tries[4]{};
    const auto remove = [&](int aId) {
        ++tries[aId];
        return aId == 2 && tries[aId] == 2;
    };
    std::vector<int> warned;
    const auto drain = [&] { return pending.Drain(remove, [&](int aId) { warned.push_back(aId); }); };
    REQUIRE_FALSE(drain());
    REQUIRE_FALSE(drain());
    CHECK(warned.empty());
    pending.Defer(3);
    for (int i = 0; i < 6; ++i)
        CHECK_FALSE(drain());
    CHECK(warned == std::vector<int>{1});
    CHECK_FALSE(drain());
    CHECK(drain());
    CHECK(drain());
    CHECK(tries[1] == 8);
    CHECK(tries[2] == 2);
    CHECK(tries[3] == 8);
    CHECK(warned == std::vector<int>{1, 3});
}
