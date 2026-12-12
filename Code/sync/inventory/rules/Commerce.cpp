#include <inventory/rules/Commerce.h>
#include <inventory/rules/Take.h>

namespace Coop
{
std::variant<Exchange, Reason> DecideTrade(const Taker* apPlayer, const Stock* apStock, const Trade& aTrade,
                                           int32_t aGoods, int32_t aGold, int32_t aTill)
{
    if (!Eligible(apPlayer, aTrade.actor))
        return Reason::Ineligible;
    if (!apStock || apStock->merchant != aTrade.merchant || apStock->item != aTrade.item || aTrade.item == kGold ||
        apStock->revision != aTrade.revision || apStock->revision == UINT64_MAX || aTrade.price < 0)
        return Reason::StaleOffer;

    switch (aTrade.side)
    {
    case Side::Buy:
        if (aTrade.price != apStock->buy || apStock->count <= 0)
            return Reason::StaleOffer;
        if (aGold < aTrade.price)
            return Reason::Insufficient;
        if (aGoods == INT32_MAX || aTill > INT32_MAX - aTrade.price)
            return Reason::Overflow;
        return Exchange{1, -aTrade.price};
    case Side::Sell:
        if (aTrade.price != apStock->sell)
            return Reason::StaleOffer;
        if (aGoods <= 0 || aTill < aTrade.price)
            return Reason::Insufficient;
        if (apStock->count == INT32_MAX || aGold > INT32_MAX - aTrade.price)
            return Reason::Overflow;
        return Exchange{-1, aTrade.price};
    }
    return Reason::StaleOffer;
}
} // namespace Coop
