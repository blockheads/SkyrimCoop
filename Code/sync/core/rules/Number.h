#pragma once
#include <algorithm>
#include <cmath>
#include <concepts>
#include <span>

namespace Coop
{
[[nodiscard]] inline bool Finite(std::span<const float> aNumbers)
{
    return std::ranges::all_of(aNumbers, [](float aNumber) { return std::isfinite(aNumber); });
}

// An amount, a distance or a time.
[[nodiscard]] bool Nonnegative(std::floating_point auto aNumber)
{
    return std::isfinite(aNumber) && aNumber >= 0;
}
} // namespace Coop
