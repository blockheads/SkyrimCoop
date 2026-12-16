#include <inventory/rules/Accounting.h>
#include <inventory/rules/Alias.h>

namespace Coop
{

ReportEffect ApplyReport(PlayerId aSender, PlayerId aHost, const Report& aReport, const Adjustment& aEdit,
                         const Bag* apHost, const Bag* apPlayer)
{
    const auto& item = aReport.amount.item;
    if (aSender != aHost && item.HasBinding() &&
        (!apHost || !apPlayer || !CanReportBinding(*apHost, *apPlayer, aReport.amount)))
        return {};
    if (aReport.drop)
        return {.apply = true, .drop = true};
    return {.apply = true,
            .gold = item.base == kGold && aEdit.accepted != 0,
            .tuition = TrainerPayment(aSender, aHost, aReport, aEdit.accepted)};
}

std::optional<Holding> SpentGold(PlayerId aPlayer, int64_t aPaid, int64_t aReported)
{
    const auto cost = aPaid + (aReported < 0 ? -aReported : 0);
    if (!cost)
        return {};
    return Holding{aPlayer, cost};
}

Cost ChargeType(ItemId aItem)
{
    return aItem == kGold ? Cost::Gold : Cost::Goods;
}

bool PaidGold(const Amount& aAmount)
{
    return ChargeType(aAmount.item.base) == Cost::Gold && aAmount.delta < 0;
}

InventoryReplay ReplayInventory(BagSource aSource)
{
    return {aSource != BagSource::HostImage, aSource != BagSource::AlreadyLoaded};
}

LedgerTransfer RouteTransfer(PlayerId aHost, PlayerId aPlayer, const Amount& aAmount, PlayerId aOther)
{
    if (aAmount.item.HasBinding())
        aPlayer = aHost;
    LedgerTransfer result{aPlayer, aPlayer == aHost};
    if (aOther != PlayerId{})
        result.other = Amount{aAmount.item, -aAmount.delta};
    return result;
}

bool InventoryAccounted(uint64_t aLast, uint64_t aChange, size_t aPending, size_t aPayments, size_t aDrops,
                        const Bag* apBag, const std::map<SubjectId, LooseItem>& aObjects, const InventoryView& aView)
{
    if (!apBag || aLast != aChange || aPending || aPayments || aDrops)
        return false;
    for (const auto& [item, count] : *apBag)
        if (aView.CountStack(item) != count)
            return false;
    for (const auto& [id, item] : aObjects)
    {
        const auto it = aView.objects.find(id);
        if (it == aView.objects.end() || it->second.present != item.present || it->second.grip != item.grip)
            return false;
    }
    return true;
}
} // namespace Coop
