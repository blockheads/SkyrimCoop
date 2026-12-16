#include <algorithm>
#include <animation/rules/PoseTime.h>

namespace Coop
{
PoseJoin JoinPose(std::optional<uint64_t> aLast, uint64_t aTick)
{
    // A new owner may restart the clock.
    if (aLast && aTick < *aLast)
        return PoseJoin::Restart;
    // A second generate in one engine frame replaces that sample.
    return aLast && aTick == *aLast ? PoseJoin::Replace : PoseJoin::Append;
}

double NextSpacing(double aSpacing, uint64_t aLast, uint64_t aTick)
{
    return aSpacing + (std::min(static_cast<double>(aTick - aLast), 100.0) - aSpacing) * 0.05;
}

std::optional<PosePick> PickPose(std::span<const uint64_t> aTicks, double aSpacing, uint64_t aPlayback)
{
    if (aTicks.size() < 2)
        return {};
    // Between the samples around playback less 1.5 owner frames (actor-movement.md, 63581).
    const double at = static_cast<double>(aPlayback) - 1.5 * aSpacing;
    if (at >= static_cast<double>(aTicks.front()))
        return PosePick{0};
    for (size_t age = 1; age < aTicks.size(); ++age)
    {
        const auto from = static_cast<double>(aTicks[age]);
        if (at >= from)
            return PosePick{age, static_cast<float>((at - from) / static_cast<double>(aTicks[age - 1] - aTicks[age]))};
    }
    return PosePick{aTicks.size() - 1};
}
} // namespace Coop
