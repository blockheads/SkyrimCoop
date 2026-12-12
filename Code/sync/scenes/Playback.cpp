#include <algorithm>
#include <scenes/Playback.h>
#include <scenes/rules/Playback.h>
#include <scenes/rules/Screen.h>
#include <utility>

namespace Coop
{
void ScreenPlayback::Change(ScenePort& aPort, const ScreenChange& aChange)
{
    if (m_detached)
        return;
    auto next = ChangeScreen(m_layers, aChange);
    const auto step = ScreenStep(m_layers, next, aChange.effect);
    std::optional<ScreenEffect> perspective;
    if (aChange.effect.release && aChange.effect.op != ScreenOp::Perspective)
        perspective = ScreenStep(m_layers, next, {.op = ScreenOp::Perspective, .release = true});
    m_layers.swap(next);
    if (step && step->op != ScreenOp::Camera)
        Play(aPort, *step);
    if (perspective && !m_detached)
        Play(aPort, *perspective);
}

void ScreenPlayback::Play(ScenePort& aPort, const ScreenEffect& aEffect)
{
    if (aEffect.op == ScreenOp::Driven)
        m_retryDriven.reset();
    const auto plan = DecideScreenStep(m_taken, aPort.Read(), aEffect);
    if (!plan.play || aPort.Play(*plan.play, nullptr))
        m_taken = plan.taken;
    else if (aEffect.op == ScreenOp::Driven)
        m_retryDriven = aEffect;
}

bool ScreenPlayback::Directing() const
{
    return m_camera.has_value() || m_taken.first.has_value() || m_taken.driven;
}

void ScreenPlayback::ReturnCamera(ScenePort& aPort)
{
    if (!std::exchange(m_camera, {}) || aPort.Read().target != m_installed)
        return;
    const SceneTarget target{.restore = m_previous};
    aPort.Play({.op = ScreenOp::Camera, .release = true}, &target);
}

void ScreenPlayback::Scene(ScenePort& aPort, const CopyView& aView)
{
    const auto package = PlayerScenePackage(aView);
    if (m_detached)
        return;
    if (package == m_package)
    {
        if (m_retryDriven)
            Play(aPort, *std::exchange(m_retryDriven, {}));
        return;
    }
    // A local layer, distinct from any VM script or host action holding SetPlayerAIDriven.
    constexpr ActionId scene{UINT64_MAX};
    Change(aPort, {{}, scene, {.op = ScreenOp::Driven, .release = package == 0, .form = package}});
    m_package = package;
}

void ScreenPlayback::Camera(ScenePort& aPort, const CopyView& aView, std::span<const ActorSource> aSources)
{
    if (m_detached)
        return;
    const auto held = std::ranges::find_if(m_layers.rbegin(), m_layers.rend(),
                                           [](const auto& layer) { return layer.effect.op == ScreenOp::Camera; });
    if (held == m_layers.rend())
        return ReturnCamera(aPort);
    const auto target = CameraTarget(held->effect.target, aView, aSources);
    if (target == m_camera)
        return;
    ReturnCamera(aPort);
    if (target)
    {
        const auto previous = aPort.Read().target;
        if (aPort.Play(held->effect, &*target))
        {
            m_previous = previous;
            m_camera = target;
            m_installed = aPort.Read().target;
        }
    }
}

void ScreenPlayback::Detach(ScenePort* apOld)
{
    if (std::exchange(m_detached, true))
        return;
    if (!apOld)
        return; // The replacement owns its own camera, controls and forms.
    ReturnCamera(*apOld);
    for (const auto& release : ReleaseScreen(std::exchange(m_layers, {})))
        Play(*apOld, release);
}
} // namespace Coop
