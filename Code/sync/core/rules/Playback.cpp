#include <algorithm>
#include <core/rules/Playback.h>

namespace Coop
{
LocalTick ClockOrigin::Local(WriterTick aStamp) const
{
    // A zero timestamp is an inherited pose. It has no ordering in this writer's stream.
    if (!aStamp.value || std::max(local.value, writer.value) - std::min(local.value, writer.value) <= 400)
        return {aStamp.value};
    if (aStamp.value < writer.value)
        return {local.value - std::min(local.value, writer.value - aStamp.value)};
    return {local.value + std::min(aStamp.value - writer.value, UINT64_MAX - local.value)};
}

ClockOrigin ObserveStamp(ClockOrigin aOrigin, LocalTick aReceipt, WriterTick aStamp)
{
    if (!aStamp.value)
        return aOrigin;
    const auto mapped = aOrigin.Local(aStamp);
    if (!aOrigin.writer.value || (mapped.value > aReceipt.value && mapped.value - aReceipt.value > 400))
        return {aReceipt, aStamp};
    return aOrigin;
}

PlaybackTime AdvanceClock(PlaybackTime aLast, uint64_t aNow, std::span<const Arrival> aArrivals)
{
    // Keep the last three seconds of jitter. Steer at 85–110% without rewinding a displayed frame.
    uint64_t late{};
    for (const auto& arrival : aArrivals)
        if (arrival.now >= arrival.stamp && aNow >= arrival.now && aNow - arrival.now <= 3000)
            late = std::max(late, arrival.now - arrival.stamp);
    const uint64_t delay = std::min<uint64_t>(late, 340) + 60;
    const auto target = aNow > delay ? aNow - delay : 0;
    if (!aLast.now || (target > aLast.tick && target - aLast.tick > 1000))
        return {aNow, target, delay};
    if (aNow <= aLast.now)
        return aLast;
    const auto dt = aNow - aLast.now;
    const auto tick = std::clamp(target, aLast.tick + dt * 85 / 100, aLast.tick + dt * 110 / 100);
    return {aNow, std::min(tick, aNow), delay};
}
} // namespace Coop
