#pragma once
#include <cstdint>
#include <nlohmann/json_fwd.hpp>

namespace TestHarness
{
[[nodiscard]] nlohmann::json PackageCondition(uint32_t aActor);
} // namespace TestHarness
