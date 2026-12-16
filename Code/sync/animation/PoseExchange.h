#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace Coop
{
// Track 2 of the newer generator output, one hkQsTransform per posed bone.
struct PoseBone
{
    std::array<float, 4> translation{};
    std::array<float, 4> rotation{0.f, 0.f, 0.f, 1.f};
    std::array<float, 4> scale{1.f, 1.f, 1.f, 1.f};
};
static_assert(sizeof(PoseBone) == 48);

// Owned by one graph registration. Only the serialized graph worker touches the history.
// Copy the output before Skyrim swaps its buffers. Reuse all six allocations at steady LOD.
class PoseTimeline
{
  public:
    PoseTimeline();
    void Clear();
    // A new owner may restart the clock. A lower tick discards all prior samples.
    void Add(uint64_t aTick, std::span<const std::byte> aBones);
    // An empty track after load must leave the skeleton untouched (63581, foot IK).
    [[nodiscard]] bool Show(uint64_t aPlayback, std::span<std::byte> aBones);
    [[nodiscard]] std::span<const PoseBone> Shown(uint64_t aPlayback);
    static void Blend(std::span<const PoseBone> aFrom, std::span<const PoseBone> aTo, float aWeight,
                      std::vector<PoseBone>& aOut);

  private:
    struct Pose
    {
        uint64_t tick{};
        std::vector<PoseBone> bones;
    };
    [[nodiscard]] const Pose& Back(size_t aAge) const;
    std::array<Pose, 6> m_poses;
    size_t m_next{};
    size_t m_count{};
    double m_spacing;
    std::vector<PoseBone> m_shown;
};
} // namespace Coop
