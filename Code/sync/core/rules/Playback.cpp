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

void WriterClock::Graph(LocalTick aPresentation, WriterTick aStamp)
{
    if (sampled || !aStamp.value)
        return;
    // A late graph point may already be due on the inherited timeline. Keep that
    // head start, but never project a fresh idle into the future using an old position.
    if (!graph.writer.value && movement.writer.value && movement.Local(aStamp).value <= aPresentation.value)
        graph = movement;
    graph = ObserveStamp(graph, aPresentation, aStamp);
}

LocalTick WriterClock::Observe(LocalTick aReceipt, WriterTick aStamp, bool aSample)
{
    movement = ObserveStamp(movement, aReceipt, aStamp);
    if (aSample && aStamp.value)
        sampled = true;
    return movement.Local(aStamp);
}

ClockOrigin WriterClock::Presentation() const
{
    return sampled || !graph.writer.value ? movement : graph;
}

bool PlaybackGap(uint64_t aPrevious, uint64_t aNow)
{
    return aPrevious && aNow > aPrevious && aNow - aPrevious > 1000;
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
    if (aNow <= aLast.now)
        return aLast;
    const auto dt = aNow - aLast.now;
    if (!aLast.now || PlaybackGap(aLast.now, aNow))
        return {aNow, std::max(aLast.tick, target), delay};

    // At 144 Hz every integer step at 110% rounds down to a normal frame. Carry the remainder
    // until it buys a whole millisecond, then stop steering as soon as we meet the target.
    const auto behind = aLast.now - aLast.tick;
    const auto scaled = dt * (behind > delay ? 22u : 17u) + aLast.fraction;
    const auto advanced = aLast.tick + std::min(scaled / 20, aNow - aLast.tick);
    if ((behind > delay && advanced < target) || (behind < delay && advanced > target))
        return {aNow, advanced, delay, scaled % 20};
    return {aNow, std::max(aLast.tick, target), delay};
}
} // namespace Coop
