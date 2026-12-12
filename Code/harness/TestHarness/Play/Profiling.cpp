#include <TestHarness/Play/Profiling.h>

#if COOP_PROFILER
#include <Breadcrumbs.h>
#include <TestHarness/Play/LocalPlay.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <map>
#include <nlohmann/json.hpp>
#include <psapi.h>
#include <string>
#include <vector>

namespace TestHarness::Profiling
{
namespace
{
using Clock = std::chrono::steady_clock;
using Json = nlohmann::json;

// Main-loop intervals, including time spent outside the VM update. Keep the last minute at up to 273 fps.
struct FrameTime
{
    Clock::time_point end;
    double ms{};
};
std::array<FrameTime, 16384> s_history{};
Clock::time_point s_last{};
size_t s_frames{};
uint64_t s_stalls{};

Json FrameTimes(int64_t aWindowMs)
{
    const auto window = std::chrono::milliseconds(std::clamp<int64_t>(aWindowMs, 1, 60000));
    std::vector<double> times;
    auto oldest = s_last;
    const auto count = std::min(s_frames, s_history.size());
    for (size_t i = 0; i < count; ++i)
    {
        const auto& frame = s_history[(s_frames - 1 - i) % s_history.size()];
        if (s_last - frame.end > window)
            break;
        times.push_back(frame.ms);
        oldest = frame.end;
    }
    Json result{{"frames", times.size()}, {"window_s", std::chrono::duration<double>(s_last - oldest).count()}};
    if (!times.empty())
    {
        std::ranges::sort(times);
        const auto rank = [&times](size_t aPercent) { return times[(times.size() * aPercent - 1) / 100]; };
        result["frame_ms"] = {{"p50", rank(50)}, {"p95", rank(95)}, {"p99", rank(99)}, {"max", times.back()}};
    }
    return result;
}
} // namespace

void Frame() noexcept
{
    const auto now = Clock::now();
    if (s_last != Clock::time_point{})
    {
        const double ms = std::chrono::duration<double, std::milli>(now - s_last).count();
        s_history[s_frames % s_history.size()] = {now, ms};
        ++s_frames;
        if (ms > 100.0) // VanillaHarness.cpp
            ++s_stalls;
    }
    s_last = now;
}

Json Perf(int64_t aWindowMs)
{
    auto perf = FrameTimes(aWindowMs);
    const char* names[512]{};
    uint64_t totals[512]{};
    std::map<std::string, uint64_t> calls;
    const auto count = Breadcrumbs::Totals(names, totals, std::size(names));
    for (size_t i = 0; i < count; ++i)
        calls[names[i]] += totals[i];
    perf["calls"] = std::move(calls);
    // Cumulative payload bytes sent this session. The rewrite has no per-message receive or count history.
    perf["sent_bytes"] = Coop::LocalPlay::SentBytes();

    PROCESS_MEMORY_COUNTERS_EX memory{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)))
        perf["memory_mb"] = {{"working_set", memory.WorkingSetSize >> 20}, {"private", memory.PrivateUsage >> 20}};

    // The top-level counters are cumulative. perf.frames counts only the selected window.
    return {{"ok", true}, {"frames", {{"frames", s_frames}, {"stalls", s_stalls}}}, {"perf", std::move(perf)}};
}
} // namespace TestHarness::Profiling
#endif
