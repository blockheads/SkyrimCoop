#pragma once
#include <copy/CopyTypes.h>
#include <scenes/SceneTypes.h>

namespace Coop
{
struct ScreenStepPlan
{
    TakenScreen taken;
    std::optional<ScreenEffect> play;
};

[[nodiscard]] uint32_t PlayerScenePackage(const CopyView& aView);

// Save each control's previous state on the first take. A later release cannot enable an unrelated lock.
[[nodiscard]] ScreenStepPlan DecideScreenStep(TakenScreen aTaken, ScreenView aNow, ScreenEffect aEffect);
[[nodiscard]] std::optional<SceneTarget> CameraTarget(ActorLife aBody, const CopyView& aView,
                                                      std::span<const ActorSource> aSources);
} // namespace Coop
