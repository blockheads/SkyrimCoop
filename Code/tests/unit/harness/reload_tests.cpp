#include <catch2/catch.hpp>
#include <hotreload/Request.h>

using namespace CoopReload;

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
