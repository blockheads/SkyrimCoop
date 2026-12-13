#include <catch2/catch.hpp>
#include <hotreload/Request.h>
#ifdef _WIN32
#include <hotreload/HookSpace.h>
#endif

using namespace CoopReload;

#ifdef _WIN32
TEST_CASE("A swap requires room for the whole client and the outer game loop", "[harness][hot-reload]")
{
    HookSpace space;
    CHECK_FALSE(space.EnoughForSwap());
    CHECK_FALSE(space.ReleaseOne());
    REQUIRE(space.Refill() >= HookSpace::kBlocksPerSwap);
    REQUIRE(space.EnoughForSwap());
    const auto before = space.Remaining();
    REQUIRE(space.ReleaseOne());
    CHECK(space.Remaining() == before - 1);
    while (space.Remaining() >= HookSpace::kBlocksPerSwap)
        REQUIRE(space.ReleaseOne());
    CHECK_FALSE(space.EnoughForSwap());
    CHECK(space.Refill() > 0);
    CHECK(space.EnoughForSwap());
    while (space.Remaining())
        REQUIRE(space.ReleaseOne());
    CHECK_FALSE(space.ReleaseOne());
}
#endif

TEST_CASE("One reload stays pending across busy frames and swaps just once", "[harness][hot-reload]")
{
    Request request;
    CHECK(request.Poll(0, true) == Step::Idle);
    request.Start(12);
    CHECK(request.Poll(23, false) == Step::Wait);
    CHECK(request.Pending());
    CHECK(request.Poll(52, true) == Step::Swap);
    CHECK_FALSE(request.Pending());
    CHECK(request.Poll(72, true) == Step::Idle);
}

TEST_CASE("A second request cannot postpone refusal when a job never finishes", "[harness][hot-reload]")
{
    Request request;
    request.Start(1000);
    request.Start(15000);
    CHECK(request.Poll(20999, false) == Step::Wait);
    CHECK(request.Poll(21000, false) == Step::Refuse);
    CHECK(request.Poll(21001, true) == Step::Idle);
    request.Start(21002);
    CHECK(request.Poll(21003, true) == Step::Swap);
}
