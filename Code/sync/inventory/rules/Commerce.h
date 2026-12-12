#pragma once
#include <inventory/InventoryTypes.h>
#include <variant>

namespace Coop
{
[[nodiscard]] std::optional<Tuition> TrainerPayment(PlayerId aPlayer, PlayerId aHost, const Report& aReport,
                                                     int32_t aAccepted);

struct Exchange
{
    int32_t goods{};
    int32_t gold{};
};

[[nodiscard]] std::variant<Exchange, Reason> DecideTrade(const Taker* apPlayer, const Stock* apStock,
                                                         const Trade& aTrade, int32_t aGoods, int64_t aGold,
                                                         int32_t aTill);
} // namespace Coop
