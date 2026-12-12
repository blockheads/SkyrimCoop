#include <algorithm>
#include <party/rules/Payment.h>

namespace Coop
{
int64_t Combined(std::span<const Holding> aHoldings)
{
    int64_t total = 0;
    for (const auto row : aHoldings)
        total += std::max(0, row.count);
    return total;
}

std::vector<Holding> Split(int64_t aRequest, std::span<const Holding> aHoldings, Cost aKind, PlayerId aPicker)
{
    if (aHoldings.empty() || aRequest <= 0)
        return {};
    const int64_t total = Combined(aHoldings);
    int64_t remaining = std::min(aRequest, total);
    if (aKind == Cost::Gold && total >= aRequest)
        remaining -= remaining % static_cast<int64_t>(aHoldings.size());

    std::vector<Holding> balances(aHoldings.begin(), aHoldings.end());
    const auto picker = std::ranges::find(balances, aPicker, &Holding::player);
    if (picker != balances.end())
        std::rotate(balances.begin(), picker, picker + 1);
    auto debits = balances;
    for (auto& row : debits)
        row.count = 0;
    while (remaining > 0)
    {
        const auto active = std::ranges::count_if(balances, [](Holding aRow) { return aRow.count > 0; });
        // Exhaust short purses before assigning odd units. Only the last pass uses priority.
        const auto share = std::max<int64_t>(1, remaining / active);
        for (size_t i = 0; i < balances.size() && remaining > 0; ++i)
        {
            auto& left = balances[i].count;
            if (left <= 0)
                continue;
            const auto amount = static_cast<int32_t>(std::min<int64_t>(left, share));
            debits[i].count += amount;
            left -= amount;
            remaining -= amount;
        }
    }
    return debits;
}

Source QuantitySource(const QuantityContext& aContext, ItemId aItem)
{
    if (aContext.object)
        return Source::Specific;
    if (aContext.operation == Operation::Personal || aContext.operation == Operation::Menu)
        return Source::Personal;
    if (aItem == kGold)
        return Source::Party;
    if (!aContext.active || aContext.quest == SubjectId{} || aContext.playerAlias == SubjectId{})
        return Source::Personal;
    for (const auto& filter : aContext.filters)
        if (aContext.quest == filter.quest && aContext.playerAlias == filter.alias &&
            std::ranges::find(filter.forms, aItem) != filter.forms.end())
            return Source::Party;
    return Source::Personal;
}
} // namespace Coop
