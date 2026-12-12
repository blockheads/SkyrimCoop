#pragma once
#include <optional>
#include <span>
#include <world/VisualTypes.h>

namespace Coop
{
[[nodiscard]] bool RelayVisual(bool aHost, bool aInterpreting, bool aScript, bool aPersonal);
[[nodiscard]] bool ValidVisual(const WorldVisual& aVisual);
[[nodiscard]] VisualTarget NameVisual(VisualAnchor aAnchor, uint32_t aHandle, ActorLife aLocal,
                                      std::span<const ActorSource> aSources, ObjectId aObject);
[[nodiscard]] std::optional<WorldVisual> DescribeVisual(const VisualCue& aCue, VisualTarget aTarget,
                                                        VisualTarget aFacing, bool aSnapshot);
[[nodiscard]] bool SameVisual(const WorldVisual& aFirst, const WorldVisual& aSecond);

enum class VisualStep : uint8_t
{
    Forget,
    Wait,
    Draw,
    Stop
};

struct VisualPlan
{
    VisualStep step{};
    float seconds{};
};

[[nodiscard]] VisualPlan DecideVisual(const Showing& aShowing, uint64_t aNow, bool aGone, bool aReady,
                                       uint64_t aModel);
} // namespace Coop
