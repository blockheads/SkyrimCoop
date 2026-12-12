#pragma once
#include <cstdint>
#include <nlohmann/json_fwd.hpp>

namespace TestHarness
{
[[nodiscard]] nlohmann::json Senses(uint32_t aActor, uint32_t aTarget, bool aQueryEye);
} // namespace TestHarness
