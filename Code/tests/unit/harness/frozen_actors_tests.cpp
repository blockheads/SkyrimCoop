#include <catch2/catch.hpp>
#include <harness/TestHarness/Play/BodyControl.h>
#include <vector>

namespace
{
using Frozen = TestHarness::Bodies::FrozenActors<int>;
using Life = Frozen::Life;
} // namespace

// A host NPC killed while staged frozen never finished dying, and drifted keyframed into a hillside.
TEST_CASE("A dying frozen actor is thawed once, the living stay frozen", "[frozen-actors]")
{
    Frozen frozen;
    frozen.Remember(10, 100);
    frozen.Remember(20, 200);
    const auto read = [](uint32_t aHandle, int) { return aHandle == 20 ? Life::Dead : Life::Alive; };
    std::vector<int> restored;
    const auto restore = [&](uint32_t, int aBefore) { restored.push_back(aBefore); };
    frozen.Poll(read, restore);
    frozen.Poll(read, restore);
    CHECK(restored == std::vector<int>{200});
    frozen.Stop(restore);
    frozen.Stop(restore);
    CHECK(restored == std::vector<int>{200, 100});
}

TEST_CASE("An actor gone before thaw is forgotten and cannot restore into a reused form", "[frozen-actors]")
{
    Frozen frozen;
    frozen.Remember(10, 100);
    int reads = 0;
    const auto gone = [&](uint32_t, int) {
        ++reads;
        return Life::Gone;
    };
    const auto unexpected = [](uint32_t, int) { FAIL("restored stale state"); };
    frozen.Poll(gone, unexpected);
    frozen.Poll(gone, unexpected);
    CHECK(reads == 1);
    CHECK_FALSE(frozen.Thaw(10, unexpected));
    CHECK(frozen.Remember(11, 300) == 300);
}

TEST_CASE("Refreezing preserves the original settings and a manual thaw consumes them", "[frozen-actors]")
{
    Frozen frozen;
    frozen.Remember(10, 100);
    CHECK(frozen.Remember(10, 200) == 100);
    int restored = 0;
    CHECK(frozen.Thaw(10, [&](uint32_t, int aBefore) { restored = aBefore; }));
    CHECK(restored == 100);
    frozen.Poll([](uint32_t, int) { return Life::Dead; }, [](uint32_t, int) { FAIL("thawed twice"); });
}
