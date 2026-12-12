#pragma once
#include <holders/HolderTypes.h>
#include <variant>

namespace Coop
{
struct StockEdit
{
    bool chest{};
    HolderEdit edit;
};

struct Sale
{
    std::vector<StockEdit> writes;
    std::vector<Amount> player;
};

// Bound a missing native reference across frames. Waiting for a live menu reader costs no attempts.
inline constexpr uint32_t kProviderAttempts = 120;
[[nodiscard]] std::optional<HolderEdit> RemainingReturn(const HolderEdit& aEdit, const HolderRead& aAfter);
[[nodiscard]] bool ValidShop(const ShopStock& aStock);
[[nodiscard]] std::variant<Sale, Reason> PlanBarter(const ShopStock& aStock, BarterPrice aPrice,
                                                    const HolderMove& aSelection, const Bag& aBag);
} // namespace Coop
