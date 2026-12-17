#pragma once
#include <Values/ActorMotion.h>
#include <copy/CopyTypes.h>
#include <scenes/ScenePort.h>

namespace Coop
{
// Main loop only. The load hook can release the old player's screen before Skyrim reuses the slot.
class ScreenPlayback
{
  public:
    void Change(ScenePort& aPort, const ScreenChange& aChange);
    void Scene(ScenePort& aPort, const CopyView& aView, const MotionState* apHost);
    void Camera(ScenePort& aPort, const CopyView& aView, std::span<const ActorSource> aSources);
    void Detach(ScenePort* apOld);
    [[nodiscard]] bool Directing() const;
    [[nodiscard]] uint32_t SavedControls() const
    {
        return m_taken.controls & Control::map;
    }

  private:
    void Play(ScenePort& aPort, const ScreenEffect& aEffect);
    void ReturnCamera(ScenePort& aPort);
    void EndWalk(ScenePort& aPort);

    ScreenLayers m_layers;
    TakenScreen m_taken;
    std::optional<SceneTarget> m_camera;
    std::optional<ScreenEffect> m_retryDriven;
    uint32_t m_previous{}, m_installed{};
    std::optional<PackageSlot> m_package;
    bool m_walking{};
    bool m_detached{};
};
} // namespace Coop
