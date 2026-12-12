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

[[nodiscard]] bool ValidShop(const ShopStock& aStock);
[[nodiscard]] std::variant<Sale, Reason> PlanBarter(const ShopStock& aStock, BarterPrice aPrice,
                                                    const HolderMove& aSelection, const Bag& aBag);
} // namespace Coop
