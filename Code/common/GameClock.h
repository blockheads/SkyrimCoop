#pragma once

// The game's time: steady_clock, or the time GameTests advance (docs/design/testing.md, Test time). Measurements of
// real cost (profiling, join metrics) and dates keep their own clocks.
#include <atomic>
#include <chrono>

namespace GameClock
{
using Point = std::chrono::steady_clock::time_point;
using Source = Point (*)() noexcept;

// The source in use: constant-initialized, so no guard on the read.
[[nodiscard]] inline std::atomic<Source>& SourceInUse() noexcept
{
    static std::atomic<Source> s_source{nullptr};
    return s_source;
}

[[nodiscard]] inline Point Now() noexcept
{
    const Source cSource = SourceInUse().load(std::memory_order_relaxed);
    return cSource ? cSource() : std::chrono::steady_clock::now();
}

// GameTests' main only: every Now() from aSource (nullptr: the wall again).
inline void SetSource(Source aSource) noexcept
{
    SourceInUse().store(aSource, std::memory_order_relaxed);
}
} // namespace GameClock
