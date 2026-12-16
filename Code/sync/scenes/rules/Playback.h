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
[[nodiscard]] ScreenStepPlan DecideScreenStep(TakenScreen aTaken, ScreenView aNow, ScreenEffect aEffect);
[[nodiscard]] std::optional<SceneTarget> CameraTarget(ActorLife aBody, const CopyView& aView,
                                                      std::span<const ActorSource> aSources);

struct ScreenSequence
{
    ScreenLayers next;
    std::optional<ScreenEffect> play, perspective;
};
enum class PlayResult : uint8_t { Applied, Retry, Failed };
struct WalkControl
{
    bool change{}, retry{};
};
struct PackageChange
{
    bool end{}, start{};
};
struct CameraChange
{
    bool restore{};
    std::optional<SceneTarget> target;
    std::optional<ScreenEffect> effect;
};
[[nodiscard]] ScreenSequence SequenceScreen(const ScreenLayers& aLayers, const ScreenChange& aChange,
                                            const ScreenImages& aImages);
[[nodiscard]] PlayResult ScreenPlayed(ScreenOp aOp, std::optional<bool> aSuccess);
[[nodiscard]] WalkControl ControlWalk(bool aWalk, bool aWalking, bool aRetry);
[[nodiscard]] PackageChange ChangePackage(bool aWalk, uint32_t aPackage, bool aDriven,
                                          const std::optional<PackageSlot>& aCurrent);
[[nodiscard]] std::optional<ScreenEffect> FailedPackage(const std::optional<PackageSlot>& aStarted);
[[nodiscard]] CameraChange ChangeCamera(const ScreenLayers& aLayers, const std::optional<SceneTarget>& aCurrent,
                                         const CopyView& aView, std::span<const ActorSource> aSources);
[[nodiscard]] bool DirectingScreen(bool aCamera, const TakenScreen& aTaken);
[[nodiscard]] bool RestoreCamera(std::optional<uint32_t> aCurrent, uint32_t aInstalled);
[[nodiscard]] std::optional<ScreenEffect> ReleaseDriven(const TakenScreen& aTaken);

} // namespace Coop
