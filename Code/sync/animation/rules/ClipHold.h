#pragma once
#include <chrono>

namespace Coop
{
using ClipTime = std::chrono::steady_clock::time_point;

// Longer than a trap's clip; a looping trap's next animation holds again.
inline constexpr std::chrono::seconds kClipHeld{15};

[[nodiscard]] ClipTime ClipHeldUntil(ClipTime aStarted) noexcept;
[[nodiscard]] bool HoldsClip(ClipTime aUntil, ClipTime aNow) noexcept;
} // namespace Coop
