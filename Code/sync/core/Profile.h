#pragma once

// Tracy, when built with the profiler option (COOP_PROFILER; docs/design/testing.md, Profiling). Idle until a
// profiler connects. Zones and plots only inside our update (World::Update, run from the VM update's job), never in
// hooks: Profile::Stop runs between frames before a hot reload unloads us.
#if COOP_PROFILER
#include <tracy/Tracy.hpp>
#define PROFILE_ZONE(acpName) ZoneScopedN(acpName)
#define PROFILE_FRAME() FrameMark
#define PROFILE_PLOT(acpName, aValue) TracyPlot(acpName, aValue)
#define PROFILE_PLOT_CONFIG(acpName, aFormat) TracyPlotConfig(acpName, aFormat, true, true, 0)
#else
#define PROFILE_ZONE(acpName)
#define PROFILE_FRAME()
#define PROFILE_PLOT(acpName, aValue)
#define PROFILE_PLOT_CONFIG(acpName, aFormat)
#endif

namespace Profile
{
// Before our hooks run (manual lifetime: no Tracy in DllMain) and after they are removed.
void Start() noexcept;
void Stop() noexcept;
// Once a frame from World::Update: hook call rates, network and memory plots.
void PlotFrame() noexcept;
} // namespace Profile

#if COOP_PROFILER
#include <atomic>
#include <chrono>
#include <cstdint>
#endif

namespace Profile::ActorCalls
{
// Time our callback only. Never enter Tracy or allocate from a Skyrim worker.
// The profiler client explicitly arms the counters for the measurement window.
struct Counter
{
#if COOP_PROFILER
    std::atomic<uint64_t> calls;
    std::atomic<uint64_t> nanoseconds;
#endif
};
inline Counter level, regenerate, value;

#if COOP_PROFILER
inline std::atomic<bool> measuring{};
class Measure
{
    using Clock = std::chrono::steady_clock;

  public:
    explicit Measure(Counter& aCounter)
    {
        if (measuring.load(std::memory_order_relaxed))
        {
            m_counter = &aCounter;
            m_start = Clock::now();
        }
    }
    ~Measure()
    {
        if (!m_counter)
            return;
        const auto elapsed = std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - m_start);
        m_counter->nanoseconds.fetch_add(static_cast<uint64_t>(elapsed.count()), std::memory_order_relaxed);
        m_counter->calls.fetch_add(1, std::memory_order_relaxed);
    }
    Measure(const Measure&) = delete;
    Measure& operator=(const Measure&) = delete;
    Measure(Measure&&) = delete;
    Measure& operator=(Measure&&) = delete;

  private:
    Clock::time_point m_start;
    Counter* m_counter{};
};
#else
struct Measure
{
    explicit Measure(Counter&)
    {
    }
};
#endif
} // namespace Profile::ActorCalls
