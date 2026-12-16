#pragma once
#include <Values/Holdings.h>

namespace Coop
{
// Arrival and live drops both require a portable stack. A binding moves one existing list.
[[nodiscard]] inline bool ValidDrop(const Quantity& aStack)
{
    const auto& item = aStack.item;
    if (!item.WellFormed() || item.quest || item.cannotWear || item.worn || item.wornLeft || aStack.count <= 0 ||
        aStack.count > INT16_MAX)
        return false;
    return !item.HasBinding() || (aStack.count == 1 && item.base < ItemId{0xff000000} && item.base != kGold);
}
} // namespace Coop
