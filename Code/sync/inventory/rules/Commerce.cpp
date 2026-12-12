#include <inventory/rules/Commerce.h>
#include <inventory/rules/Take.h>

namespace Coop
{
std::optional<Tuition> TrainerPayment(PlayerId aPlayer, PlayerId aHost, const Report& aReport, int32_t aAccepted)
{
    // 52667 already put a host student's gold in the real trainer. A guest paid its copy.
    if (aPlayer == aHost || !aReport.trainer || aReport.trainer->life == LifeId{} ||
        aReport.trainer->actor == SubjectId{} || aReport.drop || aReport.amount.item.base != kGold ||
        aReport.amount.item.RequiresActorState() ||
        aAccepted >= 0 || aAccepted == INT32_MIN)
        return {};
    return Tuition{*aReport.trainer, -aAccepted, aReport.amount.item};
}

std::variant<Exchange, Reason> DecideTrade(const Taker* apPlayer, const Stock* apStock, const Trade& aTrade,
                                           int32_t aGoods, int64_t aGold, int32_t aTill)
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
