#pragma once
#include <cstdint>
#include <nlohmann/json_fwd.hpp>

namespace TestHarness
{
// A horse's network subject, including the high bit for an actor created by the host.
[[nodiscard]] nlohmann::json MountStatus(uint64_t aHorse);
} // namespace TestHarness
