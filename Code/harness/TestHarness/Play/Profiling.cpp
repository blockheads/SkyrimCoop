#include <TestHarness/Play/Profiling.h>

#if COOP_PROFILER
#include <Breadcrumbs.h>
#include <Diagnostics/Perf.h>
#include <TestHarness/Play/LocalPlay.h>
#include <algorithm>
#include <chrono>
#include <map>
#include <nlohmann/json.hpp>
#include <psapi.h>
#include <string>

namespace TestHarness::Profiling
{
namespace
{
using Json = nlohmann::json;

Json Messages(int64_t aWindowMs)
{
    using namespace std::chrono;
    const auto now = duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
    auto rows = Json::array();
    uint64_t bytes{};
    for (const auto& entry : Diagnostics::Traffic(Diagnostics::Messages().Since(), now - aWindowMs))
    {
        if (entry.Local)
            continue;
        bytes += entry.Bytes;
        if (rows.size() < 25)
            rows.push_back({{"name", entry.Name}, {"way", std::string(1, static_cast<char>(entry.Way))},
                            {"count", entry.Count}, {"bytes", entry.Bytes}, {"connection", entry.Peer}});
    }
    return {{"bytes", bytes}, {"top", std::move(rows)}, {"window_s", static_cast<double>(aWindowMs) / 1000.0}};
}
} // namespace

Json Perf(int64_t aWindowMs)
{
    const auto window = std::clamp<int64_t>(aWindowMs, 1, 60000);
    const auto frame = Diagnostics::Frames().Last(window);
    Json perf{{"frames", frame.Frames}, {"window_s", frame.Seconds},
              {"frame_ms", {{"p50", frame.FrameP50}, {"p95", frame.FrameP95},
                            {"p99", frame.FrameP99}, {"max", frame.FrameMax}}},
              {"update_ms", {{"p50", frame.UpdateP50}, {"p95", frame.UpdateP95}, {"max", frame.UpdateMax}}},
              {"messages", Messages(window)}};
    const char* names[512]{};
    uint64_t totals[512]{};
    std::map<std::string, uint64_t> calls;
    const auto count = Breadcrumbs::Totals(names, totals, std::size(names));
    for (size_t i = 0; i < count; ++i)
        calls[names[i]] += totals[i];
    perf["calls"] = std::move(calls);
    // Cumulative session bytes also cover packets that have aged out of the diagnostic ring.
    perf["sent_bytes"] = Coop::LocalPlay::SentBytes();

    PROCESS_MEMORY_COUNTERS_EX memory{};
    if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&memory), sizeof(memory)))
        perf["memory_mb"] = {{"working_set", memory.WorkingSetSize >> 20}, {"private", memory.PrivateUsage >> 20}};

    // The top-level counters are cumulative. perf.frames counts only the selected window.
    return {{"ok", true}, {"frames", {{"frames", frame.TotalFrames}, {"stalls", frame.TotalStalls}}}, {"perf", std::move(perf)}};
}
} // namespace TestHarness::Profiling
#endif
