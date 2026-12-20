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
// An effect at a player's camera is that player's own view. Every other effect is seen by all.
[[nodiscard]] bool SeesVisual(const WorldVisual& aVisual, bool aOnPlayer, ActorLife aViewer);
[[nodiscard]] bool SameVisual(const WorldVisual& aFirst, const WorldVisual& aSecond);
// A stop with nothing named: every temp effect ends, as Game.ClearTempEffects (41398) did on the host.
[[nodiscard]] bool ClearsEffects(const WorldVisual& aVisual);
// The latest trip still travelling when a clear arrives; the clear waits until it has landed.
[[nodiscard]] std::optional<ActionId> ClearAfter(std::span<const ActionId> aUnlanded);
[[nodiscard]] bool ClearDue(std::optional<ActionId> aAfter, std::span<const ActionId> aUnlanded);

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
