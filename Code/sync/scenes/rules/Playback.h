#pragma once
#include <Values/ActorMotion.h>
#include <copy/CopyTypes.h>
#include <scenes/SceneTypes.h>

namespace Coop
{
struct ScreenStepPlan
{
    TakenScreen taken;
    std::optional<ScreenEffect> play;
};

[[nodiscard]] uint32_t PlayerScenePackage(const CopyView& aView, const MotionState* apHost);
[[nodiscard]] bool CanWalk(const ScenePlayer& aPlayer, SubjectId aCell, uint32_t aPackage, bool aDriving,
                           const std::optional<PackageSlot>& aInstalled);

// Save each control's previous state on the first take. A later release cannot enable an unrelated lock.
[[nodiscard]] ScreenStepPlan RestoreControls(TakenScreen aTaken, ScreenView aNow, uint32_t aSaved,
                                              const ScreenLayers& aLayers);
[[nodiscard]] ScreenStepPlan DecideScreenStep(TakenScreen aTaken, ScreenView aNow, ScreenEffect aEffect);
[[nodiscard]] std::optional<SceneTarget> CameraTarget(ActorLife aBody, const CopyView& aView,
                                                      std::span<const ActorSource> aSources);
} // namespace Coop
