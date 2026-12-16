#include <catch2/catch.hpp>
#include <mounts/rules/Boarding.h>

using namespace Coop;

TEST_CASE("A passenger offer appears only after player and native prompts give way", "[mounts]")
{
    CHECK(DecideRidePrompt(false, {}) == RidePrompt::Hide);
    CHECK(DecideRidePrompt(true, {}) == RidePrompt::Show);
    CHECK(DecideRidePrompt(false, true) == RidePrompt::Hide);
    CHECK(DecideRidePrompt({}, {}) == RidePrompt::ReadNative);
    CHECK(DecideRidePrompt({}, true) == RidePrompt::Show);
    CHECK(DecideRidePrompt({}, false) == RidePrompt::OfferPassenger);
}
