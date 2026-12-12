#pragma once
#include <cstdint>
#include <nlohmann/json_fwd.hpp>

namespace TestHarness
{
// Earliest published remote player registration, before waiting for a model or a graph.
[[nodiscard]] uint32_t PlayerCopy();
[[nodiscard]] nlohmann::json RegisteredForms(const nlohmann::json& aForms);
[[nodiscard]] nlohmann::json Population(uint64_t aFrames, int64_t aFrameMs);
} // namespace TestHarness
