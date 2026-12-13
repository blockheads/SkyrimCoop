#include <algorithm>
#include <scenes/Playback.h>
#include <scenes/rules/Playback.h>
#include <scenes/rules/Screen.h>
#include <utility>

namespace Coop
{
void RefreshImages(ScreenLayers& aLayers, const ScenePort& aPort, std::optional<ActionId> aPresented)
{
    for (auto it = aLayers.begin(); it != aLayers.end();)
    {
        // An arrival can share the frame of a new Apply, before the host's first playback.
        if (it->effect.op == ScreenOp::Image && (!aPresented || it->id <= *aPresented))
        {
            const auto elapsed = ImageElapsed(aPort.Image(it->effect.form));
            if (!elapsed)
            {
                it = aLayers.erase(it);
                continue;
            }
            it->effect.resume = *elapsed;
        }
        ++it;
    }
}

void ScreenPlayback::Change(ScenePort& aPort, const ScreenChange& aChange)
{
    if (m_detached)
        return;
    if (aChange.effect.op == ScreenOp::Image)
        RefreshImages(m_layers, aPort);
    auto next = ChangeScreen(m_layers, aChange);
    const auto& call = aChange.effect;
    const auto image = call.op == ScreenOp::Image && call.release ? aPort.Image(call.form) : std::nullopt;
    const auto step = ScreenStep(m_layers, next, call, image);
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

void ScreenPlayback::EndWalk(ScenePort& aPort)
{
    if (const auto package = std::exchange(m_package, {}))
        aPort.EndPackage(*package);
}

void ScreenPlayback::Scene(ScenePort& aPort, const CopyView& aView, const MotionState* apHost)
{
    if (m_detached)
        return;
    const auto package = PlayerScenePackage(aView, apHost);
    const bool walk =
        package && apHost &&
        CanWalk(aPort.Stage(apHost->latest.place), apHost->latest.place.cell, package, m_taken.driven, m_package);

    // This layer can overlap a script's independent SetPlayerAIDriven.
    constexpr ActionId scene{UINT64_MAX};
    if (walk != m_walking)
    {
        m_walking = walk;
        Change(aPort, {{}, scene, {.op = ScreenOp::Driven, .release = !walk}});
    }
    else if (m_retryDriven)
    {
        const auto retry = *m_retryDriven; // Play clears the pending request before it calls the engine.
        Play(aPort, retry);
    }

    if (m_detached)
        return;
    if (m_package && (!walk || m_package->form != package))
        EndWalk(aPort);
    if (walk && m_taken.driven && !m_package)
    {
        m_package = aPort.StartPackage(package);
        if (!m_package)
        {
            m_walking = false;
            Change(aPort, {{}, scene, {.op = ScreenOp::Driven, .release = true}});
        }
    }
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
    RefreshImages(m_layers, *apOld);
    for (const auto& release : ReleaseScreen(std::exchange(m_layers, {})))
        Play(*apOld, release);
    if (m_taken.driven)
        Play(*apOld, {.op = ScreenOp::Driven, .release = true});
    EndWalk(*apOld);
}
} // namespace Coop
