#include <algorithm>
#include <cmath>
#include <functional>
#include <physics/rules/Stream.h>

namespace Coop
{
namespace
{
float Distance(BodyVector a, BodyVector b)
{
    return std::hypot(a.x - b.x, a.y - b.y, a.z - b.z);
}
} // namespace

bool NearBody(const BodySample& aSample, const std::optional<Location>& aViewer, uint32_t aBodySpace,
              uint32_t aViewerSpace)
{
    // A spectator or a new arrival may have no player motion yet.
    if (!aViewer)
        return true;
    if (aSample.root.cell != aViewer->cell && (!aBodySpace || aBodySpace != aViewerSpace))
        return false;
    const BodyVector eye{aViewer->x, aViewer->y, aViewer->z};
    return std::ranges::any_of(aSample.parts, [&](const auto& part) { return Distance(eye, part.position) <= 4096; });
}

float BodyPriority(const BodyReceipt& aLast, const BodySample& aSample, uint64_t aNow)
{
    const auto age = aNow - std::min(aNow, aLast.sentAt);
    // Even a small displacement eventually outranks the fastest fresh throw.
    return static_cast<float>(age) + std::min(250.f, Distance(aLast.position, aSample.parts.front().position));
}

BodyBatch SelectBodies(BodyBudget aBudget, std::span<BodyCandidate> aDue, uint64_t aNow)
{
    const auto dt = aNow - std::min(aNow, aBudget.updated);
    aBudget.updated = aNow;
    aBudget.available = std::min(aBudget.burst, aBudget.available + aBudget.rate * static_cast<float>(dt) / 1000.f);
    uint64_t total{};
    for (const auto& item : aDue)
        total += item.bytes;
    if (static_cast<float>(total) <= aBudget.available)
    {
        aBudget.available -= static_cast<float>(total);
        return {aBudget, aDue.size()};
    }
    std::ranges::sort(aDue, std::greater{}, &BodyCandidate::priority);
    BodyBatch result{aBudget};
    for (const auto& item : aDue)
    {
        const auto bytes = static_cast<float>(item.bytes);
        if (bytes > result.left.available)
            break;
        result.left.available -= bytes;
        ++result.count;
    }
    return result;
}
} // namespace Coop
