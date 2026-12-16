#include <inventory/rules/Alias.h>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Bag.h>
#include <inventory/rules/Drops.h>
#include <inventory/rules/Objects.h>

namespace Coop
{

bool ReadyBase(ItemId aReading, ItemId aBase, bool aReadback, bool aCollecting)
{
    return (aReading == ItemId{} || aReading == aBase) && !aReadback && !aCollecting;
}

std::optional<Amount> DropDebit(const Amount& aChange, const GroundStack& aGround)
{
    if (!MatchesDrop(aChange, aGround.stack))
        return {};
    return Amount{aChange.item, -aGround.stack.count};
}

bool RecordOriginal(uint64_t aBefore, uint64_t aChange)
{
    return aBefore != aChange;
}

std::optional<AliasEdit> AliasLoss(const Amount& aChange, const InventoryView& aView, const Bag& aCurrent,
                                   bool aPlaying)
{
    if (aChange.delta != -1 || aChange.item.alias == SubjectId{} || !aPlaying)
        return {};
    return ChangedAlias(aView, aChange.item, aCurrent);
}

AliasLossStep ReportAliasLoss(const AliasEdit& aEdit, bool aPort, std::optional<bool> aGone)
{
    if (!aPort)
        return AliasLossStep::Skip;
    if (aEdit.after || aGone == true)
        return AliasLossStep::Report;
    return aGone ? AliasLossStep::Hold : AliasLossStep::Inspect;
}

std::optional<Tuition> QueueLesson(ActorLife aTrainer, int32_t aPaid)
{
    if (aPaid <= 0)
        return {};
    return Tuition{aTrainer, aPaid};
}

int32_t PayLesson(const Amount& aChange, const Tuition* apBill)
{
    if (aChange.item.base != kGold || aChange.item.RequiresActorState() || aChange.delta >= 0 || !apBill)
        return 0;
    return std::min(-aChange.delta, apBill->paid);
}

ChangeReport PlanChange(const Amount& aAmount, bool aReadback, const std::optional<Amount>& aEcho, bool aPlaying,
                        const InventoryView& aView)
{
    if (aReadback)
        return {};
    if (aEcho == aAmount)
        return {.clearEcho = true};
    if (!aPlaying || !aAmount.item.WellFormed() || !aAmount.delta || aAmount.delta == INT32_MIN)
        return {};
    const auto total = ApplyAmount(aView.CountStack(aAmount.item), aAmount.delta);
    return {.total = total, .mark = total && aAmount.item.HasBinding() && *total > 0};
}

TransferReadback AfterTransfer(const Amount& aAmount, const Bag* apPending)
{
    TransferReadback plan{aAmount.delta > 0 && aAmount.item.HasBinding()};
    if (apPending)
    {
        const auto it = apPending->find(aAmount.item);
        const auto count = it == apPending->end() ? 0 : it->second;
        plan.expected = static_cast<int32_t>(std::clamp<int64_t>(int64_t{count} + aAmount.delta, 0, INT32_MAX));
    }
    return plan;
}

bool ReadyToDress(bool aAdjustment, bool aReadback, bool aCollecting)
{
    return !aAdjustment && !aReadback && !aCollecting;
}

DressStep AfterDress(std::optional<bool> aDressed)
{
    if (!aDressed)
        return DressStep::Finish;
    return *aDressed ? DressStep::Review : DressStep::Retry;
}

bool ReadyToAdjust(const PendingAdjustment& aWork, bool aReadback, bool aCollecting, bool aChanged)
{
    return !aWork.waiting && !aReadback && !aCollecting && !aChanged;
}

AdjustmentResult ResolveAdjustment(int64_t aDesired, std::optional<int32_t> aBefore, int32_t aSent)
{
    AdjustmentResult result{AfterAdjust(aDesired, aBefore, aSent), aSent != 0};
    if (aBefore)
        result.expected = int64_t{*aBefore} + aSent;
    return result;
}

bool StoryGarment(ItemId aItem)
{
    return aItem != ItemId{} && aItem < ItemId{0xff000000};
}

bool ValidAliasEdit(const AliasEdit& aEdit)
{
    return aEdit.before.alias != SubjectId{} && aEdit.before.WellFormed();
}

QuantityStep ReceiveQuantity(const Quantity& aCount)
{
    if (!aCount.item.WellFormed() || aCount.count < 0)
        return QuantityStep::Ignore;
    if (!aCount.item.HasBinding())
        return QuantityStep::Adjust;
    return aCount.count ? QuantityStep::Mark : QuantityStep::Remember;
}

bool RelativeQuantity(const Amount& aAmount)
{
    return aAmount.item.WellFormed() && !aAmount.item.HasBinding();
}

InventoryActions FrameInventory(bool aHost, bool aPlaying)
{
    return {aHost, !aHost && aPlaying, aPlaying, aPlaying};
}

bool MissingSelected(const StackKey& aItem, int32_t aCount, const Bag& aSelected)
{
    return aCount && !aSelected.contains(aItem);
}

bool BagSettled(const std::map<SubjectId, ObjectWork>& aObjects, const BagWork& aWork)
{
    if (aWork.review || aWork.dropped || aWork.originals || aWork.readbacks || aWork.changed || aWork.adjustments ||
        aWork.edits || aWork.clothes)
        return false;
    return std::ranges::none_of(aObjects, [](const auto& aRow) { return BlocksSave(aRow.second); });
}
} // namespace Coop
