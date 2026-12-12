#pragma once

#include <cstdint>
#include <filesystem>
#include <nlohmann/json_fwd.hpp>

namespace TestHarness::Profiling
{
#if COOP_PROFILER
// Main loop, once per Poll. Perf reads the completed frame intervals without starting a capture.
void Frame() noexcept;
[[nodiscard]] nlohmann::json Perf(int64_t aWindowMs);

// Sampler.cpp. Commands and shutdown run on the main thread, before the plugin unloads.
[[nodiscard]] nlohmann::json Sample(const std::filesystem::path& aDirectory, const nlohmann::json& aRequest);
[[nodiscard]] nlohmann::json SampleResult();
void StopSampler() noexcept;
#endif
} // namespace TestHarness::Profiling
