#pragma once

#include <cstdint>
#include <filesystem>
#include <nlohmann/json_fwd.hpp>

namespace TestHarness::Profiling
{
#if COOP_PROFILER
// The same completed intervals and application-message history as player reports.
[[nodiscard]] nlohmann::json Perf(int64_t aWindowMs);

// Sampler.cpp. Commands and shutdown run on the main thread, before the plugin unloads.
[[nodiscard]] nlohmann::json Sample(const std::filesystem::path& aDirectory, const nlohmann::json& aRequest);
[[nodiscard]] nlohmann::json SampleResult();
void StopSampler() noexcept;
#endif
} // namespace TestHarness::Profiling
