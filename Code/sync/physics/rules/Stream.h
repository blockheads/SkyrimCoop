#pragma once
#include <Values/BodyMotion.h>
#include <optional>
#include <span>

namespace Coop
{
// A viewer's allowance covers unreliable clutter only. The full precision
// sample is roughly four times the size of the old packed frame.
struct BodyBudget
{
    float rate{32768};
    float burst{16384}; // A whole 255-part group fits.
    float available{burst};
    uint64_t updated{};
};
struct BodyReceipt
{
    uint64_t tick{};
    uint64_t sentAt{};
    BodyVector position;
};
struct BodyCandidate
{
    BodyId id;
    uint32_t bytes{};
    float priority{};
};
struct BodyBatch
{
    BodyBudget left;
    std::vector<BodyId> send;
};

[[nodiscard]] bool NearBody(const BodySample& aSample, const std::optional<Location>& aViewer,
                            uint32_t aBodySpace = 0, uint32_t aViewerSpace = 0);
[[nodiscard]] float BodyPriority(const BodyReceipt& aLast, const BodySample& aSample, uint64_t aNow);
[[nodiscard]] BodyBatch SelectBodies(BodyBudget aBudget, std::span<BodyCandidate> aDue, uint64_t aNow);
} // namespace Coop
