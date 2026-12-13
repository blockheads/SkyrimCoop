#pragma once
#include <inventory/InventoryTypes.h>
#include <vector>

namespace Coop
{
struct Adjustment
{
    int32_t accepted{};
    int32_t correction{};
};

[[nodiscard]] std::optional<Adjustment> DecideReport(const Taker* apPlayer, const Report& aReport, uint64_t aLast,
                                                     int32_t aCount);
[[nodiscard]] std::optional<Tuition> TrainerPayment(PlayerId aPlayer, PlayerId aHost, const Report& aReport,
                                                    int32_t aAccepted);
[[nodiscard]] std::optional<int64_t> ApplyAmount(int64_t aTotal, int32_t aDelta);
[[nodiscard]] int32_t Missing(int64_t aDesired, int32_t aObserved);
[[nodiscard]] std::vector<Amount> StackChanges(const Bag& aBefore, const Bag& aAfter);
[[nodiscard]] std::vector<Amount> LocalChanges(const InventoryView& aView,
                                               const std::map<StackKey, PendingAdjustment>& aPending, ItemId aBase,
                                               const Bag& aCurrent);
[[nodiscard]] std::optional<Quantity> StoryClothes(const Bag& aBag, ItemId aBase);
[[nodiscard]] FollowUp AfterAdjust(int64_t aDesired, std::optional<int32_t> aBefore, int32_t aSent);
} // namespace Coop
