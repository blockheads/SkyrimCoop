#include <array>
#include <catch2/catch.hpp>
#include <world/rules/Activation.h>
#include <world/rules/Changes.h>
#include <world/rules/Console.h>
#include <world/rules/NpcMove.h>
#include <world/rules/Presentation.h>
#include <world/rules/Refresh.h>
#include <world/rules/Traps.h>
#include <world/rules/Variables.h>
#include <world/rules/Visuals.h>

namespace
{
using namespace Coop;
constexpr ActorLife player{SubjectId{10}, LifeId{3}};
constexpr PlayerId guest{8};
constexpr PlayerId host{2};
constexpr ObjectId door{123};
constexpr ObjectId birth{0xff000123, ActionId{7}};
} // namespace

TEST_CASE("An unchanged placed reference can gain or lose save coverage", "[world][objects]")
{
    ObjectFacts here{{door.form, 9}, 42, ObjectKind::Door};
    here.recorded = ObjectLocked;
    auto first = CaptureObject(door, here, ObjectLocked, {}, nullptr);
    REQUIRE(first.record);
    CHECK(first.delivery == ObjectDelivery::Broadcast);
    CHECK(first.stamp);
    first.record->recorded = ActionId{5};
    CHECK_FALSE(RequiresSnapshot(first.record->recorded, ActionId{5}));
    CHECK(RequiresSnapshot(first.record->recorded, ActionId{4}));
    CHECK_FALSE(CaptureObject(door, here, ObjectLocked, {}, &*first.record).record);
    here.recorded = 0;
    const auto clear = CaptureObject(door, here, ObjectLocked, {}, &*first.record);
    REQUIRE(clear.record);
    CHECK(clear.delivery == ObjectDelivery::None);
    CHECK(RequiresSnapshot(clear.record->recorded, ActionId{5}));
    here.recorded = ObjectLocked;
    CHECK(CaptureObject(door, here, ObjectLocked, {}, &*clear.record).stamp);
    const auto animation = CaptureObject(door, here, ObjectGraph, {}, &*first.record);
    REQUIRE(animation.record);
    CHECK(animation.record->animated);
    CHECK(animation.record->recorded == ActionId{});
    CHECK_FALSE(animation.record->latest.fields & ObjectGraph);
    const auto lid = CaptureObject(door, here, ObjectOpen, {}, &*animation.record);
    REQUIRE(lid.record);
    CHECK(lid.record->poseLid);
    CHECK_FALSE(lid.stamp);
    here.state.flags.deleted = true;
    CHECK_FALSE(RecordClip(door, here, &*lid.record));
}

TEST_CASE("A reused form does not inherit the last hazard or lose its birthplace", "[world][objects]")
{
    ObjectFacts here{{birth.form, 7}, 42, ObjectKind::Hazard};
    here.state.pose.cell = 54;
    CHECK(PlanPlacement(here.address, ObjectOrigin::Explosion, {}, nullptr, false).step == BirthStep::ProbeBlast);
    CHECK(InspectBirth(ObjectOrigin::Explosion, true).track);
    CHECK(PlanPlacement(here.address, ObjectOrigin::Attached, here, nullptr, true).step == BirthStep::Ignore);
    const auto plan = PlanPlacement(here.address, ObjectOrigin::Placed, here, nullptr, false);
    CHECK(plan.track);
    CHECK_FALSE(plan.snap);
    const auto prior = PlacementRecord(plan, here, birth.birth);
    REQUIRE(prior);
    CHECK(LostHazard(here.address, &*prior));
    CHECK_FALSE(LostHazard({birth.form, 9}, &*prior));
    here.address.handle = 9;
    here.kind = ObjectKind::Chest;
    const auto adopt = PlanPlacement(here.address, ObjectOrigin::Attached, here, &*prior, true);
    CHECK(adopt.retire);
    CHECK(adopt.snap);
    CHECK(adopt.step == BirthStep::Share);
    CHECK(ReferenceMask(birth, ObjectMove, true) == ObjectMove);
    CHECK(ReferenceMask(door, ObjectMove | ObjectOpen, true) == ObjectOpen);
    CHECK(LifetimeProbes(10, 6).count == 4);
    CHECK(LifetimeProbes(10, 6).remaining == 2);
}

TEST_CASE("Deferred damage waits for a model and rechecks the live birth", "[world][activation]")
{
    ObjectFacts here{{birth.form, 7}, 42};
    here.state.health = 50;
    ObjectReport cut{birth, here.base, {}, ObjectHealth};
    cut.state.health = 25;
    CHECK(DeferredDamage(birth, here, &cut) == CutStep::Keep);
    here.model = true;
    CHECK(DeferredDamage(door, here, &cut) == CutStep::Drop);
    CHECK(DeferredDamage(birth, here, &cut) == CutStep::Apply);
    auto deeper = cut;
    deeper.state.health = 20;
    CHECK(ReplaceDamage(&cut, deeper));
    CHECK_FALSE(ReplaceDamage(&deeper, cut));
    CHECK(CancelDamage(ObjectDirty{birth.form, ObjectHealth}) == birth.form);
    CHECK_FALSE(CancelDamage(ObjectDirty{birth.form, ObjectOpen}));
    here.state.health = 10;
    CHECK(DeferredDamage(birth, here, &cut) == CutStep::Drop);
    CHECK(FinishPull(here, {}) == PullStep::Refresh);
    here.blocked = true;
    CHECK(FinishPull(here, {}) == PullStep::Capture);
    CHECK(FinishPull(here, {false, "start"}) == PullStep::CaptureAndPlay);
}

TEST_CASE("A cell wake keeps its probe reason while exact refreshes consume the budget", "[world][refresh]")
{
    auto request = RestRequestFor(player, door, ActionId{5}, ObjectOpen);
    const auto missing = MissingRefresh(request, 10, 256);
    CHECK(missing.evict);
    CHECK(missing.row.due == 11);
    const RefreshWait sleeping{request, UINT64_MAX, 4};
    const auto pulse = RetryRefresh(sleeping, 20, false, false, true, 0);
    CHECK_FALSE(pulse.read);
    CHECK(pulse.row.due == 21);
    const auto held = RetryRefresh(pulse.row, 21, false, false, false, 8);
    CHECK_FALSE(held.read);
    CHECK(held.row.cellProbe);
    const auto due = RetryRefresh(held.row, 22, false, false, false, 7);
    CHECK(due.read);
    CHECK(due.probe);
    CHECK(due.row.due == UINT64_MAX);
    const auto exact = RetryRefresh(sleeping, 20, true, false, true, 0);
    CHECK(exact.read);
    CHECK_FALSE(exact.probe);
    CHECK(exact.row.due == 21);
    request.observed = ObjectLocked;
    const auto merged = MergeRefresh(sleeping, request, 40);
    REQUIRE(merged);
    CHECK(merged->due == 40);
    CHECK(merged->request.observed == (ObjectLocked | ObjectOpen));
    request.seen = ActionId{6};
    CHECK_FALSE(MergeRefresh(sleeping, request, 40));
}

TEST_CASE("Only a matching completed rest verifies saved bits after reattachment", "[world][rest]")
{
    const ActionId rest{7};
    ObjectFacts here{{door.form, 9}, 42, ObjectKind::Door};
    here.recorded = ObjectLocked;
    const ObjectOrder query{guest, RestRequestFor(player, door, rest, ObjectOpen)};
    CHECK_FALSE(DescribeRefresh(guest, rest, query, here, nullptr));
    CHECK_FALSE(DescribeRefresh(host, {}, query, here, nullptr));
    const auto reply = DescribeRefresh(host, rest, query, here, nullptr);
    REQUIRE(reply);
    auto state = reply->latest;
    CHECK_FALSE(ReceiveObject(state, rest, true, false).accept);
    state.snap = true;
    CHECK_FALSE(ReceiveObject(state, rest, false, false).accept);
    auto receipt = ReceiveObject(state, rest, true, false);
    REQUIRE(receipt.verify);
    CHECK(receipt.consume);
    CHECK(receipt.clearPrediction);
    receipt.verify->address = here.address;
    CHECK_FALSE(VerifyPlacement(*receipt.verify, state, here).record);
    here.recorded = 0;
    CHECK(VerifyPlacement(*receipt.verify, state, here).record & ObjectLocked);
    here.address.handle = 11;
    CHECK_FALSE(VerifyPlacement(*receipt.verify, state, here).record);
    CHECK(ScanRest({}, 5).reset);
    CHECK(ScanRest(rest, 5).until == 15005);
    CHECK(RestTimedOut(rest, 15005, 15005));
}

TEST_CASE("Access and animation replay only retain outstanding work", "[world][objects]")
{
    ObjectFacts here{{door.form, 9}, 42, ObjectKind::Passage};
    const ObjectReport access{door, here.base, {}, ObjectLocked};
    CHECK(PresentObject(access, 0, ObjectLocked, true, false, here, nullptr).forget);
    CHECK_FALSE(PresentObject(access, 0, ObjectLocked, true, true, here, nullptr).forget);
    CHECK(PresentObject(access, 0, ObjectLocked, true, false, {}, nullptr).waiting == ObjectLocked);
    const auto wake = WakeObject(door, player, &access, 0, false, here);
    CHECK_FALSE(wake.waiting);
    REQUIRE(wake.request);
    CHECK(wake.request->observed == ObjectLocked);
    CHECK(PendingBeforeEdit(ObjectOpen | ObjectLocked, &access) == ObjectOpen);
    CHECK_FALSE(PendingBeforeEdit(ObjectOpen, nullptr));
    here.model = true;
    CHECK(ReplayClip(100, 150, here, {}) == ClipReplay::Play);
    CHECK(ReplayClip(100, 150, here, false) == ClipReplay::Retry);
    CHECK(ReplayClip(100, 15100, here, false) == ClipReplay::Discard);
    CHECK(ReceiveClip({door, "start", guest}, host, true).consume);
    CHECK_FALSE(ReceiveClip({door, "start", guest}, host, true).queue);
    CHECK(ReceiveClip({door, "start"}, host, true).queue);
    CHECK_FALSE(ReceiveClip({door, "start", host}, host, false).queue);
}

TEST_CASE("NPC moves and commands require the current requester and a usable target", "[world][commands]")
{
    const auto owner = std::pair{player, guest};
    const ActorLife npc{SubjectId{35}, LifeId{6}};
    std::array sources{ActorSource{npc, 12, 25}};
    NpcMove move{player, npc};
    move.target = player;
    CHECK_FALSE(PlanNpcMove(move, {}, sources, nullptr, &owner).destination);
    CHECK(PlanNpcMove(move, {}, sources, &owner, &owner).destination.has_value());
    sources[0].playback = guest;
    CHECK_FALSE(PlanNpcMove(move, {}, sources, &owner, &owner).destination);
    const WorldCommand place{player, WorldOp::Place, 42, 3};
    CHECK(PlanWorldCommand(place, nullptr) == WorldCommandStep::Ignore);
    CHECK(PlaceCommand(place, SpawnPoint{DropSite{54}, true}).npcs == 3);
    const auto items = PlaceCommand(place, SpawnPoint{DropSite{54}, false});
    REQUIRE(items.drop);
    CHECK(items.drop->stack.count == 3);
}

TEST_CASE("Shared counters, traps and persistent visuals preserve local ownership", "[world][inputs]")
{
    CHECK(RouteGlobal({12, true, 1}, false, true) == GlobalAction::Personal);
    CHECK(RouteGlobal({12, false, 1}, false, true) == GlobalAction::Points);
    const GlobalReading pool{.form = 12, .beastPoints = true};
    const auto overspent = ApplyBeastPoints(pool, -1);
    CHECK(overspent.refresh);
    CHECK_FALSE(overspent.total);
    CHECK(TrapContact(false, false, false, {}, false, true).step == TrapStep::Send);
    CHECK(TrapContact(false, false, false, {}, false, false).step == TrapStep::Drop);
    CHECK(TrapContact(true, true, true, {}, false, false).step == TrapStep::Native);
    const VisualCue active{.target = 1, .form = 2, .lifetime = 5};
    CHECK_FALSE(RetainedVisual(active, false, nullptr, {}));
    CHECK(RetainedVisual(active, true, nullptr, {}).has_value());
    CHECK_FALSE(RetainedVisual(active, true, nullptr, std::array{active}));
    const auto waiting = AfterDraw({}, false, 3, 50);
    REQUIRE(waiting);
    CHECK(waiting->retry == 300);
}
