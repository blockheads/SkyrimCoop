#pragma once
#include <cstdint>
#include <span>

namespace Coop
{
struct WriterTick
{
    uint64_t value{};
};
struct LocalTick
{
    uint64_t value{};
};

struct ClockOrigin
{
    LocalTick local;
    WriterTick writer;
    [[nodiscard]] LocalTick Local(WriterTick aStamp) const;
};

// A snapshot may have sat idle much longer than the playback buffer.
[[nodiscard]] ClockOrigin ObserveStamp(ClockOrigin aOrigin, LocalTick aReceipt, WriterTick aStamp);

// A stationary actor can have a fresh idle and a much older inherited position.
// Keep their time estimates independent until a live movement sample arrives.
struct WriterClock
{
    ClockOrigin movement;
    ClockOrigin graph;
    bool sampled{};
    void Graph(LocalTick aPresentation, WriterTick aStamp);
    [[nodiscard]] LocalTick Observe(LocalTick aReceipt, WriterTick aStamp, bool aSample);
    [[nodiscard]] ClockOrigin Presentation() const;
};

struct PlaybackFrame
{
    LocalTick through;
    ClockOrigin origin;
    [[nodiscard]] bool Due(WriterTick aStamp) const
    {
        return origin.Local(aStamp).value <= through.value;
    }
};

struct Arrival
{
    uint64_t now{};
    uint64_t stamp{};
};

struct PlaybackTime
{
    uint64_t now{};
    uint64_t tick{};
    uint64_t delay{};
    uint64_t fraction{}; // Twentieths of a millisecond left over after steering.
};
[[nodiscard]] bool PlaybackGap(uint64_t aPrevious, uint64_t aNow);
[[nodiscard]] PlaybackTime AdvanceClock(PlaybackTime aLast, uint64_t aNow, std::span<const Arrival> aArrivals);
} // namespace Coop
