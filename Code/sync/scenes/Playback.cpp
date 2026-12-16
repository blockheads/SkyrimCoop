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
    const auto& call = aChange.effect;
    ScreenImages images;
    if (call.op == ScreenOp::Image)
    {
        images = aPort.Images();
        m_layers = RefreshImages(std::move(m_layers), images, {});
    }
    auto sequence = SequenceScreen(m_layers, aChange, images);
    m_layers.swap(sequence.next);
    if (sequence.play)
        Play(aPort, *sequence.play);
    if (sequence.perspective && !m_detached)
        Play(aPort, *sequence.perspective);
}

void ScreenPlayback::Play(ScenePort& aPort, const ScreenEffect& aEffect)
{
    if (aEffect.op == ScreenOp::Driven)
        m_retryDriven.reset();
    const auto plan = DecideScreenStep(m_taken, aPort.Read(), aEffect);
    const auto played = plan.play ? std::optional{aPort.Play(*plan.play, nullptr)} : std::nullopt;
    const auto result = ScreenPlayed(aEffect.op, played);
    if (result == PlayResult::Applied)
        m_taken = plan.taken;
    else if (result == PlayResult::Retry)
        m_retryDriven = aEffect;
}

bool ScreenPlayback::Directing() const
{
    return DirectingScreen(m_camera.has_value(), m_taken);
}

void ScreenPlayback::ReturnCamera(ScenePort& aPort)
{
    const auto current = std::exchange(m_camera, {}) ? std::optional{aPort.Read().target} : std::nullopt;
    if (!RestoreCamera(current, m_installed))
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
    const auto control = ControlWalk(walk, m_walking, m_retryDriven.has_value());
    if (control.change)
    {
        m_walking = walk;
        Change(aPort, {{}, scene, {.op = ScreenOp::Driven, .release = !walk}});
    }
    else if (control.retry && m_retryDriven)
    {
        const auto retry = *m_retryDriven; // Play clears the pending request before it calls the engine.
        Play(aPort, retry);
    }

    if (m_detached)
        return;
    auto change = ChangePackage(walk, package, m_taken.driven, m_package);
    if (change.end)
    {
        EndWalk(aPort);
        // Recheck after the native package end, which can synchronously change control.
        change = ChangePackage(walk, package, m_taken.driven, m_package);
    }
    if (change.start)
    {
        m_package = aPort.StartPackage(package);
        if (const auto release = FailedPackage(m_package))
        {
            m_walking = false;
            Change(aPort, {{}, scene, *release});
        }
    }
}

void ScreenPlayback::Camera(ScenePort& aPort, const CopyView& aView, std::span<const ActorSource> aSources)
{
    if (m_detached)
        return;
    const auto change = ChangeCamera(m_layers, m_camera, aView, aSources);
    if (change.restore)
        ReturnCamera(aPort);
    if (change.target && change.effect)
    {
        const auto previous = aPort.Read().target;
        if (aPort.Play(*change.effect, &*change.target))
        {
            m_previous = previous;
            m_camera = change.target;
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
    m_layers = RefreshImages(std::move(m_layers), apOld->Images(), {});
    for (const auto& release : ReleaseScreen(std::exchange(m_layers, {})))
        Play(*apOld, release);
    if (const auto release = ReleaseDriven(m_taken))
        Play(*apOld, *release);
    EndWalk(*apOld);
}
} // namespace Coop
