#pragma once

// The game's time: steady_clock, or the time GameTests advance (docs/design/testing.md, Test time). Measurements of
// real cost (profiling, join metrics) and dates keep their own clocks.
#include <atomic>
#include <chrono>

namespace GameClock
{
using Point = std::chrono::steady_clock::time_point;
using Source = Point (*)() noexcept;

inline std::atomic<Source> g_source{nullptr};

[[nodiscard]] inline Point Now() noexcept
{
    const Source cSource = g_source.load(std::memory_order_relaxed);
    return cSource ? cSource() : std::chrono::steady_clock::now();
}

// GameTests' main only: every Now() from aSource (nullptr: the wall again).
inline void SetSource(Source aSource) noexcept
{
    g_source.store(aSource, std::memory_order_relaxed);
}
} // namespace GameClock
