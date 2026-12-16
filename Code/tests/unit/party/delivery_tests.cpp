#include <catch2/catch.hpp>
#include <party/rules/Delivery.h>

using namespace Coop;

TEST_CASE("Story grants distinguish a host observation from an item credit", "[rewards]")
{
    const Gift level{.change = StoryReward{.kind = Award::IncrementSkill, .name = "OneHanded"}};
    CHECK(PlanGrant(level, 999999, true, 1, true) == StoryGrantStep::RecordAndRead);
    CHECK(PlanGrant(level, 1000000, true, 1, true) == StoryGrantStep::Reject);
    CHECK(PlanGrant(level, 0, true, 0, true) == StoryGrantStep::Record);
    const Gift outfit{.item = ItemId{5}, .count = 1, .dress = true};
    const std::array history{outfit, level};
    const Bag bag{{StackKey{outfit.item}, 1}};
    CHECK(CreditReward(0, 1, false, 2, true).step == RewardCreditStep::Wait);
    CHECK(CreditReward(1, 1, true, 0, true).step == RewardCreditStep::Advance);
    CHECK(NextItemCredit(history, 0, 31) == RewardCreditStep::ReadBag);
    CHECK(PriceItemCredit(outfit, bag).step == RewardCreditStep::Apply);
    CHECK(PriceItemCredit(outfit, bag).amount == 0);
    CHECK(NextItemCredit(history, 1, 32) == RewardCreditStep::Wait);
    CHECK(NextItemCredit(history, 2, 0) == RewardCreditStep::Wait);
    CHECK(NextItemCredit(history, 1, 0) == RewardCreditStep::Offer);
    const auto offer = PlanRewardOffer(history, 1, 2, {}, {});
    REQUIRE(offer);
    CHECK(offer->Quiet(1));
    CHECK_FALSE(offer->Quiet(2));
}

TEST_CASE("Only a marked checkpoint may finish an in-flight reward batch", "[rewards]")
{
    CHECK(DecideReceipt(0, 1, {}) == RewardReceipt::Accept);
    CHECK(DecideReceipt(0, 1, 3) == RewardReceipt::Reject);
    CHECK(DecideReceipt(2, 1, 3) == RewardReceipt::Accept);
    CHECK(DecideReceipt(3, 1, 3) == RewardReceipt::Close);
    const CharacterId id{1};
    const ActorLife life{SubjectId{1}, LifeId{1}};
    const StoryReward removal{.kind = Award::RemoveSpell, .form = 9};
    CHECK(QueueAward(id, id, removal, 2, 2) == AwardQueue::Ignore);
    CHECK(QueueAward(id, id, removal, 0, 2) == AwardQueue::Personal);
    CHECK_FALSE(DecideCheckpoint(true, id, id, life, life, true).allow);
    CHECK(DecideCheckpoint(false, id, id, life, life, true).mark);
    CHECK_FALSE(DecideCheckpoint(false, id, id, life, {}, true).clearRepair);
    CHECK(PlanRewardFrame(true, false, {}, 2, false, life, {}, 0, 1).work == RewardWork::Resample);
    CHECK(PlanRewardFrame(true, false, 2, 2, false, life, {}, 0, 1).work == RewardWork::Verify);
    CHECK_FALSE(PlanRewardFrame(true, false, {}, 2, false, life, life, 0, 1).NeedsPort());
    CHECK(PlanRewardFrame(true, true, {}, 2, false, life, life, 0, 1).NeedsPort());
    CHECK_FALSE(PlanRewardFrame(false, true, 2, 2, false, life, life, 0, 1).NeedsPort());
    CHECK(PlanPersonal(life, {}, 0, 1) == PersonalStep::Discard);
}

TEST_CASE("Queued rewards are never submitted again while waiting for removal", "[rewards]")
{
    CHECK(RewardApplied(true, false, {}, 0).step == RewardStep::Await);
    CHECK(RewardCompletion(false, 10, 5009).step == RewardStep::Await);
    CHECK(RewardCompletion(false, 10, 5010).warning == RewardProblem::NoCompletion);
    const StoryReward removal{.kind = Award::RemovePerk, .form = 9};
    CHECK(AfterAward(removal, true, 2) == SheetRead::CheckRemoval);
    CHECK(AfterAward(removal, false, 2) == SheetRead::Skip);
    const RewardRetry final{0, 2};
    CHECK(HostSheet(false, final, 1).step == RewardStep::Advance);
    CHECK(ReadAfterAward(SheetRead::Final, removal, nullptr, final, 1).step == RewardStep::Defer);
}

TEST_CASE("Payment and transfer share the same actor-bound stack classification", "[inventory]")
{
    StackKey stack{ItemId{100}};
    CHECK_FALSE(stack.RequiresActorState());
    stack.worn = true;
    CHECK(stack.RequiresActorState());
    stack.worn = false;
    stack.wornLeft = true;
    CHECK(stack.RequiresActorState());
    stack.wornLeft = false;
    stack.cannotWear = true;
    CHECK(stack.RequiresActorState());
    stack.cannotWear = false;
    stack.quest = true;
    CHECK(stack.RequiresActorState());
    stack.quest = false;
    stack.alias = SubjectId{8};
    CHECK(stack.RequiresActorState());
}
