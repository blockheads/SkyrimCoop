#pragma once

#include <Functions/Havok.h>
#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

namespace TestHarness
{
// Between frames. Report caller stacks only when both native probes are installed.
[[nodiscard]] std::optional<nlohmann::json> WakeWatch(std::string_view aCommand, const nlohmann::json& aRequest,
                                                     bool aCallers = false);
void PollWakeWatch();
void StopWakeWatch();

// Optional harness callbacks. Keep the triggering entity only across 60849's own call to 61525.
void WatchActivation(void* apEntity, Engine::SignatureOf<60849>* apReal);
void WatchIsland(const void* apIsland);
} // namespace TestHarness
