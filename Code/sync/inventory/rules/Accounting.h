#pragma once
#include <inventory/rules/Amounts.h>
#include <party/PaymentTypes.h>

namespace Coop
{

struct ReportEffect
{
    bool apply{}, drop{}, gold{};
    std::optional<Tuition> tuition;
};
struct InventoryReplay
{
    bool floor{}, quantities{};
};
struct LedgerTransfer
{
    PlayerId player{};
    bool native{};
    std::optional<Amount> other;
};

[[nodiscard]] ReportEffect ApplyReport(PlayerId aSender, PlayerId aHost, const Report& aReport, const Adjustment& aEdit,
                                       const Bag* apHost, const Bag* apPlayer);
[[nodiscard]] std::optional<Holding> SpentGold(PlayerId aPlayer, int64_t aPaid, int64_t aReported);
[[nodiscard]] Cost ChargeType(ItemId aItem);
[[nodiscard]] bool PaidGold(const Amount& aAmount);
[[nodiscard]] InventoryReplay ReplayInventory(BagSource aSource);
[[nodiscard]] LedgerTransfer RouteTransfer(PlayerId aHost, PlayerId aPlayer, const Amount& aAmount, PlayerId aOther);
[[nodiscard]] bool InventoryAccounted(uint64_t aLast, uint64_t aChange, size_t aPending, size_t aPayments,
                                      size_t aDrops, const Bag* apBag, const std::map<SubjectId, LooseItem>& aObjects,
                                      const InventoryView& aView);
} // namespace Coop
