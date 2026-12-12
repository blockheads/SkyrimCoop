#include <animation/NextClipLoad.h>

#include <catch2/catch.hpp>

TEST_CASE("Nothing waits for a load no request came after", "[next-clip-load]")
{
    NextClipLoad next;
    CHECK_FALSE(next.Take());
}

TEST_CASE("The newest request waits for the load under way, the one it replaced is dropped", "[next-clip-load]")
{
    NextClipLoad next;
    const auto first = std::make_shared<std::atomic<bool>>(false);
    const auto second = std::make_shared<std::atomic<bool>>(false);
    next.Wait("IdleWoodPickUpEnter", first);
    next.Wait("IdleWoodPutDownEnter", second);
    CHECK(first->load());
    const auto cNext = next.Take();
    REQUIRE(cNext);
    CHECK(cNext->first == "IdleWoodPutDownEnter");
    CHECK(cNext->second == second);
    CHECK_FALSE(second->load());
    CHECK_FALSE(next.Take());
}
