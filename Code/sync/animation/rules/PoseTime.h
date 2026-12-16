#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace Coop
{
enum class PoseJoin : uint8_t
{
    Append,
    Replace,
    Restart
};

// Ages count back from the newest pose. Without a blend the older one is shown whole.
struct PosePick
{
    size_t age{};
    std::optional<float> blend; // Towards the pose one younger.
};

inline constexpr double kFrameSpacing = 1000.0 / 60.0;

[[nodiscard]] PoseJoin JoinPose(std::optional<uint64_t> aLast, uint64_t aTick);
[[nodiscard]] double NextSpacing(double aSpacing, uint64_t aLast, uint64_t aTick);
// aTicks is newest first.
[[nodiscard]] std::optional<PosePick> PickPose(std::span<const uint64_t> aTicks, double aSpacing, uint64_t aPlayback);
} // namespace Coop
