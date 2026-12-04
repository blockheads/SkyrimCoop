#include <catch2/catch.hpp>
#include <animation/ReplayGraph.h>

TEST_CASE("A refused action can take its owner's resulting graph", "[animation][replay-graph]")
{
    const bool cLoaded = GENERATE(false, true);
    uint32_t calls = 0;
    const bool cTaken = ReplayGraph::Recover(false, "owner's graph", false, [&](std::string_view acState) {
        CHECK(acState == "owner's graph");
        ++calls;
        return cLoaded;
    });
    CHECK(calls == 1);
    CHECK(cTaken == cLoaded);
}

TEST_CASE("Accepted actions and missing graph snapshots need no recovery", "[animation][replay-graph]")
{
    const bool cTaken = GENERATE(false, true);
    const auto cState = GENERATE(std::string_view{}, std::string_view{"graph"});
    if (!cTaken && !cState.empty()) return;
    CHECK(ReplayGraph::Recover(cTaken, cState, false, [](std::string_view) {
        FAIL("No native graph load is needed");
        return false;
    }) == cTaken);
}

TEST_CASE("A copy on its owner's stream never loads a refused action's graph", "[animation][replay-graph]")
{
    // Skyrim (duo, 2026-12-04): the load cleared the copy's pose outputs, its root bone went NaN and its next voice
    // line silenced the guest's game.
    CHECK_FALSE(ReplayGraph::Recover(false, "owner's graph", true, [](std::string_view) {
        FAIL("Its graph is the stream's");
        return true;
    }));
    CHECK(ReplayGraph::Recover(true, "owner's graph", true, [](std::string_view) { return false; }));
}
