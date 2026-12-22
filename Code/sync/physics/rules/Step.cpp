#include <algorithm>
#include <cmath>
#include <physics/rules/Step.h>

namespace Coop
{
std::optional<float> HavokStep(float aFrameSeconds)
{
    if (!std::isfinite(aFrameSeconds) || aFrameSeconds <= 0.f)
        return {};
    return std::min(aFrameSeconds, 1.f / 60.f);
}
} // namespace Coop
