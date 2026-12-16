#include <catch2/catch.hpp>
#include <inventory/rules/Accounting.h>
#include <inventory/rules/Alias.h>
#include <inventory/rules/Bag.h>
#include <inventory/rules/Drops.h>
#include <inventory/rules/Hand.h>
#include <inventory/rules/Objects.h>
#include <inventory/rules/Pickup.h>

namespace
{
using namespace Coop;
constexpr PlayerId host{1};
constexpr PlayerId guest{2};
constexpr SubjectId cup{30};
constexpr ActorLife body{SubjectId{12}, LifeId{4}};
const StackKey plain{ItemId{123}};
} // namespace

TEST_CASE("Pickup input separates untracked forms from a suppressed or delayed request", "[inventory][pickup]")
{
    CHECK(InterceptPickup(true, {}, 1) == PickupInput::Native);
    CHECK(InterceptPickup(false, {}, 1) == PickupInput::Suppress);
    CHECK(InterceptPickup(true, SubjectId{}, 1) == PickupInput::Suppress);
    CHECK(InterceptPickup(true, cup, 0) == PickupInput::Suppress);
    CHECK(InterceptPickup(true, cup, 1) == PickupInput::Request);
    const Quantity stack{plain, 1};
    LocalObject seen{};
    CHECK(StartTap(seen, nullptr) == LocalTap::Wait);
    seen.inWorld = true;
    CHECK(StartTap(seen, nullptr) == LocalTap::Ignore);
    seen.stack = stack;
    CHECK(StartTap(seen, nullptr) == LocalTap::Request);
    CHECK(PrepareCollection(true, {}, stack, seen).follow == FollowUp::Next);
    CHECK(PrepareCollection(false, {}, stack, seen).follow == FollowUp::Wait);
    CHECK(AfterCollection(false, 1).credit == 0);
    CHECK(AfterCollection(true, 1).follow == FollowUp::Done);
}

TEST_CASE("An alias waiting after the native move can only be inspected", "[inventory][alias]")
{
    AliasWork work{};
    CHECK(InspectAlias(work, {}, {}).access == AliasAccess::Observed);
    const auto resume = ResumeAlias(AliasStep::Inspect, work, nullptr, nullptr, nullptr, false, {}, {});
    CHECK(resume.step == AliasStep::Ready);
    CHECK(resume.operation == AliasOperation::Inspect);
    CHECK_FALSE(CanRunAlias(work, nullptr, nullptr, nullptr));
    work.operation = resume.operation;
    CHECK(CanRunAlias(work, nullptr, nullptr, nullptr));
    CHECK(InspectAlias(work, {}, {}).access == AliasAccess::ReadersBusy);
    CHECK(WakeAlias(AliasStep::WaitForReaders, work.move, true, {}, {}) == AliasStep::Ready);
}

TEST_CASE("A bound landing reuses the actual list or recovers a displaced original", "[inventory][drops]")
{
    auto bound = plain;
    bound.alias = SubjectId{0x100000001};
    LooseItem item{cup, bound, true, {}, {}, 1, DropOrigin{DropSite{123}, guest, 4}};
    CHECK(PlanDropPlacement(item, false) == DropPlacement::MoveBinding);
    CHECK(PlanDropPlacement(item, true) == DropPlacement::Original);
    CHECK(WithdrawDrop({bound, 1}) == DropWithdrawal::Recover);
    CHECK(WithdrawDrop({plain, 1}) == DropWithdrawal::Discard);
    CHECK_FALSE(InstallHostDrop(item, host, nullptr, 1));
    const Taker owner{body};
    CHECK(InstallHostDrop(item, host, &owner, 1));
    CHECK(PublishDrop(item, host, {DropState::Unloaded}).wait);
    CHECK(PublishDrop(item, host, {DropState::Bound}).debitHost);
    std::map<uint64_t, OriginalDrop> originals;
    originals[2] = OriginalDrop{{111, 88}, {{bound, 1}, DropSite{123}}};
    CHECK(PlanLanding(item, host, true, {}, originals).step == DropLanding::Wait);
    originals[2].failure = Reason::TransferFailed;
    CHECK(PlanLanding(item, host, true, {}, originals).step == DropLanding::Reuse);
    originals[2].ground.site.cell = 124;
    CHECK(PlanLanding(item, host, true, {}, originals).step == DropLanding::Recover);
    item.count = 2;
    CHECK(PlanDropPlacement(item, false) == DropPlacement::Invalid);
}

TEST_CASE("A carried object's release retains the latest acknowledged position and deliberate throw",
          "[inventory][hand]")
{
    LooseItem item{cup, plain, true, Grip{guest, ActionId{5}}, Pose{cup, ActionId{5}, 2}};
    const Pose last{cup, ActionId{5}, 3};
    CHECK(ReleasePose(cup, &item, guest, false, {}, last).send == last);
    CHECK_FALSE(EndGrip(item, false, true).newAction);
    CHECK(EndGrip(item, false, false).newAction);
    CHECK_FALSE(ExpiredHand({1, cup, 5}, 2005));
    CHECK(ExpiredHand({1, cup, 5}, 2006));
    CHECK_FALSE(SupersedesHand(&item, ActionId{6}));
    item.grip.reset();
    CHECK(SupersedesHand(&item, ActionId{6}));
    CHECK(ReleasePose(cup, &item, guest, true, {}, {}).pending->tick == 0);
}

TEST_CASE("Bag readback absorbs the first echo and separates explicit charges from native gold regrouping",
          "[inventory][commerce]")
{
    const Amount change{plain, 1};
    CHECK_FALSE(PlanChange(change, true, change, true, {}).clearEcho);
    CHECK(PlanChange(change, false, change, true, {}).clearEcho);
    CHECK_FALSE(PlanChange(change, false, {}, false, {}).total);
    CHECK(PlanChange(change, false, {}, true, {}).total == 1);
    CHECK(SpentGold(guest, 7, 5)->count == 7);
    CHECK(SpentGold(guest, 7, -3)->count == 10);
    CHECK_FALSE(SpentGold(guest, 0, 3));
    CHECK_FALSE(QueueLesson(body, 0));
    const Tuition lesson{body, 5};
    CHECK(PayLesson({StackKey{kGold}, -7}, &lesson) == 5);
    auto locked = StackKey{kGold};
    locked.cannotWear = true;
    CHECK(PayLesson({locked, -7}, &lesson) == 0);
    CHECK_FALSE(BagSettled({}, {.edits = 1}));
    CHECK(BagSettled({}, {}));
}
