#include <algorithm>
#include <cmath>
#include <physics/rules/Step.h>

namespace Coop
{
std::optional<float> HavokStep(float aFrameSeconds, uint32_t aMaxSteps)
{
    if (!std::isfinite(aFrameSeconds) || aFrameSeconds <= 0.f)
        return {};
    constexpr float longest = 1.f / 60.f;
    const auto cap = static_cast<float>(std::max(aMaxSteps, 1u));
    const auto steps = std::clamp(std::ceil(aFrameSeconds / longest), 1.f, cap);
    return aFrameSeconds / steps;
}
} // namespace Coop
