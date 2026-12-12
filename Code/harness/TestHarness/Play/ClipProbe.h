#pragma once

#include <cstdint>
#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

struct BSRecursiveLock;

namespace TestHarness
{
// Game thread. Only enable holds when the harness controls the 63980 job.
[[nodiscard]] std::optional<nlohmann::json> ClipProbe(std::string_view aCommand, const nlohmann::json& aRequest,
                                                     bool aCanHold = false);
void PollClipProbe();
void StopClipProbe();
[[nodiscard]] bool ClipJobHeld() noexcept;

// Private reader registration on the frame thread. Pass a null callback on release.
// The addresses are comparison tokens only. Neither the lock nor the callback is retained.
void WatchClipReader(const BSRecursiveLock& aLock, const void* apCallback, uint32_t aCopy);
} // namespace TestHarness
