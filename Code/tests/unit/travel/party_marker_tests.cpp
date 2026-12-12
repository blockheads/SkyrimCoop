#include <catch2/catch.hpp>
#include <maps/rules/Map.h>
#include <maps/rules/Markers.h>
#include <limits>

using namespace Coop;

TEST_CASE("Party compass bearings cross north and reject an undefined direction", "[party-markers][req:features/tools:R5]")
{
    const Location cOrigin{SubjectId{1}};
    CHECK(*CompassBearing(cOrigin, {SubjectId{1}, 0.f, 10.f, 0.f}) == Approx(0));
    CHECK(*CompassBearing(cOrigin, {SubjectId{1}, 10.f, 0.f, 0.f}) == Approx(90));
    CHECK(*CompassBearing(cOrigin, {SubjectId{1}, 0.f, -10.f, 0.f}) == Approx(180));
    CHECK(*CompassBearing(cOrigin, {SubjectId{1}, -10.f, 0.f, 0.f}) == Approx(270));
    CHECK(*CompassBearing(cOrigin, {SubjectId{1}, -0.1f, 10.f, 0.f}) > 359);
    CHECK(*CompassBearing(cOrigin, {SubjectId{1}, 0.1f, 10.f, 0.f}) < 1);
    CHECK_FALSE(CompassBearing(cOrigin, {SubjectId{1}, 0.f, 0.f, 100.f}));
    CHECK_FALSE(CompassBearing(cOrigin, {SubjectId{1}, std::numeric_limits<float>::infinity(), 0.f, 0.f}));
    CHECK_FALSE(CompassBearing(cOrigin, {SubjectId{1}, 0.f, std::numeric_limits<float>::quiet_NaN(), 0.f}));
}

TEST_CASE("Party directions never compare coordinates from unrelated spaces",
          "[party-markers][req:features/tools:R5]")
{
    Destination here{0x3C, {SubjectId{1}}};
    Destination there{0x3C, {SubjectId{2}}};
    CHECK(SharesMap(here, there));
    there.space = 0x99;
    CHECK_FALSE(SharesMap(here, there));
    there.space = 0;
    CHECK_FALSE(SharesMap(here, there));
    here.space = 0;
    CHECK_FALSE(SharesMap(here, there));
    there.place.cell = SubjectId{1};
    CHECK(SharesMap(here, there));
    here.place.cell = there.place.cell = {};
    CHECK_FALSE(SharesMap(here, there));
}

TEST_CASE("A missing body keeps its last marker only for this life",
          "[party-markers][req:features/tools:R5]")
{
    const ActorLife dead{SubjectId{44}, LifeId{2}};
    const PartyMarker last{dead, "Ria", {0, {SubjectId{1}, 70}}, false, {}};
    const Location seen{SubjectId{1}, 80};
    const MotionState motion{{dead, {}, 42, {SubjectId{1}, 60}}};
    CHECK(MarkerLocation(dead, false, seen, &motion, &last) == seen);
    CHECK(MarkerLocation(dead, false, {}, &motion, &last) == last.at.place);
    CHECK(MarkerLocation(dead, false, {}, &motion, nullptr) == motion.latest.place);
    CHECK_FALSE(MarkerLocation({dead.actor, LifeId{3}}, true, {}, &motion, &last));
}

TEST_CASE("The host orders edits only from the current player, and alone can change script flags",
          "[party-markers][req:party/the-partys:R9]")
{
    const PlayerId host{1}, guest{2};
    const ActorLife body{SubjectId{20}, LifeId{1}};
    ActorFacts facts{body, guest, true, true, {}};
    MapRequest edit{body, {{}, MapPoint{0x3c, 100, 20, 2}}};
    CHECK(AdmitMapEdit(host, guest, facts, edit));
    CHECK_FALSE(AdmitMapEdit(host, host, facts, edit));
    facts.player = false;
    CHECK_FALSE(AdmitMapEdit(host, guest, facts, edit));
    facts.player = true;
    facts.body.life = LifeId{9};
    CHECK_FALSE(AdmitMapEdit(host, guest, facts, edit));
    facts.body = body;
    edit.change.pin->x = std::numeric_limits<float>::infinity();
    CHECK_FALSE(AdmitMapEdit(host, guest, facts, edit));
    edit.change.pin = MapPoint{0xff000012, 1, 2, 3};
    CHECK_FALSE(AdmitMapEdit(host, guest, facts, edit));
    edit.change = {};
    CHECK(AdmitMapEdit(host, guest, facts, edit));
    edit.change.place = Discovery{0x14000, true, false};
    CHECK_FALSE(ReportDiscovery(false, *edit.change.place));
    CHECK(ReportDiscovery(true, *edit.change.place));
    CHECK_FALSE(AdmitMapEdit(host, guest, facts, edit));
    CHECK(AdmitMapEdit(guest, guest, facts, edit));
    edit.change.place->fastTravel = true;
    CHECK(ReportDiscovery(false, *edit.change.place));
    CHECK_FALSE(ReportDiscovery(false, {0x14000, false, true}));
    CHECK(AdmitMapEdit(host, guest, facts, edit));
    edit.change.pin = MapPoint{0x3c};
    CHECK_FALSE(AdmitMapEdit(host, guest, facts, edit));
    edit.change.pin.reset();
    edit.change.place->reference = 0xff000008;
    CHECK_FALSE(AdmitMapEdit(host, guest, facts, edit));
}
