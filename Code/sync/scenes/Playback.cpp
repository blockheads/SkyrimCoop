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
    m_layers.swap(next);
    if (step && step->op != ScreenOp::Camera)
        Play(aPort, *step);
}

void ScreenPlayback::Play(ScenePort& aPort, const ScreenEffect& aEffect)
{
    const auto plan = DecideScreenStep(m_taken, aPort.Read(), aEffect);
    if (!plan.play || aPort.Play(*plan.play, nullptr))
        m_taken = plan.taken;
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

void ScreenPlayback::Camera(ScenePort& aPort, const CopyView& aView, std::span<const ActorSource> aSources)
{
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
    for (const auto& held : std::exchange(m_layers, {}))
    {
        auto release = held.effect;
        if (release.op == ScreenOp::Camera)
            continue;
        release.release = true;
        release.duration = release.strength = 0;
        Play(*apOld, release);
    }
}
} // namespace Coop
