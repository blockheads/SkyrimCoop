#include <DeferredRelease.h>
#include <catch2/catch.hpp>

TEST_CASE("A failed actor deletion cannot block another actor or retry forever", "[copies][load]")
{
    Coop::DeferredRelease<int> pending;
    pending.Defer(1);
    pending.Defer(2);
    int tries[4]{};
    const auto remove = [&](int aId) {
        ++tries[aId];
        return aId == 2 && tries[aId] == 2;
    };
    std::vector<int> warned;
    uint64_t now{};
    const auto drain = [&] { return pending.Drain(now, remove, [&](int aId) { warned.push_back(aId); }); };
    REQUIRE_FALSE(drain());
    for (++now; now < 500; ++now)
        CHECK_FALSE(drain());
    CHECK(tries[1] == 1);
    REQUIRE_FALSE(drain());
    CHECK(warned.empty());
    pending.Defer(3);
    for (int i = 0; i < 6; ++i)
    {
        now += 500;
        CHECK_FALSE(drain());
    }
    CHECK(warned == std::vector<int>{1});
    now += 500;
    CHECK_FALSE(drain());
    now += 500;
    CHECK(drain());
    CHECK(drain());
    CHECK(tries[1] == 8);
    CHECK(tries[2] == 2);
    CHECK(tries[3] == 8);
    CHECK(warned == std::vector<int>{1, 3});
}
