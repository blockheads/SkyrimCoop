#include <catch2/catch.hpp>
#include <limits>
#include <maps/rules/Map.h>
using namespace Coop;

namespace
{
constexpr PlayerId kHost{1}, kGuest{2};
constexpr ActorLife kBody{SubjectId{20}, LifeId{1}};
const MapChange kPin{{}, MapPoint{0x3c, 100, 20, 2}};
const MapChange kSite{Discovery{0x1234, true, true}, {}};
} // namespace

TEST_CASE("A refused pin is corrected in order while a refused discovery is dropped",
          "[party-markers][req:party/the-partys:R9]")
{
    const ActorFacts living{kBody, kGuest, true, true, {}}, dead{kBody, kGuest, true, false, {}};
    CHECK(DecideMapEdit(kHost, kGuest, living, {kBody, kPin}) == MapAdmission::Admit);
    CHECK(DecideMapEdit(kHost, kGuest, living, {kBody, kSite}) == MapAdmission::Admit);
    CHECK(DecideMapEdit(kHost, kGuest, dead, {kBody, kPin}) == MapAdmission::Correct);
    CHECK(DecideMapEdit(kHost, kGuest, dead, {kBody, kSite}) == MapAdmission::Drop);
    CHECK(DecideMapEdit(kHost, kHost, living, {kBody, kPin}) == MapAdmission::Correct);
}

TEST_CASE("A failed pin returns to the host's point for whoever picked it", "[party-markers][req:party/the-partys:R9]")
{
    CHECK(DecideMapOutcome(kHost, kHost, kPin, false, MapChange{}) == MapOutcome::RestoreHere);
    CHECK(DecideMapOutcome(kHost, kGuest, kPin, false, MapChange{}) == MapOutcome::RestoreSender);
    CHECK(DecideMapOutcome(kHost, kGuest, kPin, true, MapChange{}) == MapOutcome::Pin);
    CHECK(DecideMapOutcome(kHost, kGuest, kPin, true, kPin) == MapOutcome::Nothing);
    CHECK(DecideMapOutcome(kHost, kGuest, {}, true, kPin) == MapOutcome::Pin);
    CHECK(DecideMapOutcome(kHost, kGuest, kSite, true, kPin) == MapOutcome::Place);
    CHECK(DecideMapOutcome(kHost, kGuest, kSite, false, kPin) == MapOutcome::Nothing);
}

TEST_CASE("A local pin needs control, an open session and a point on the map", "[party-markers]")
{
    CHECK(CanSubmitPin(kPin.pin, true, true));
    CHECK(CanSubmitPin({}, true, true));
    CHECK_FALSE(CanSubmitPin(kPin.pin, false, true));
    CHECK_FALSE(CanSubmitPin(kPin.pin, true, false));
    CHECK_FALSE(CanSubmitPin(MapPoint{0x3c, std::numeric_limits<float>::infinity()}, true, true));
}
