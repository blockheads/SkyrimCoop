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
[[nodiscard]] PlaybackTime AdvanceClock(PlaybackTime aLast, uint64_t aNow, std::span<const Arrival> aArrivals);
[[nodiscard]] inline bool ExpiredArrival(uint64_t aNow, const Arrival& aArrival)
{
    return aNow > aArrival.now && aNow - aArrival.now > 3000;
}
} // namespace Coop
