#include <algorithm>
#include <scenes/rules/Playback.h>

namespace Coop
{
uint32_t PlayerScenePackage(const CopyView& aView, const MotionState* apHost)
{
    if (aView.host == aView.here || !apHost || apHost->writer != aView.host)
        return 0;
    if (const auto local = aView.actors.find(aView.local.actor); local != aView.actors.end() &&
                                                                 local->second.record.actor.body == aView.local &&
                                                                 local->second.record.actor.state.dead)
        return 0;
    const auto it = aView.actors.find(apHost->latest.body.actor);
    if (it == aView.actors.end())
        return 0;
    const auto& row = it->second.record;
    if (!row.player || row.owner != aView.host || row.actor.body != apHost->latest.body)
        return 0;
    const auto& state = row.actor.state;
    return state.scene && !state.dead ? state.package : 0;
}

bool CanWalk(const ScenePlayer& aPlayer, SubjectId aCell, uint32_t aPackage, bool aDriving,
             const std::optional<PackageSlot>& aInstalled)
{
    if (aCell == SubjectId{} || aPlayer.cell == SubjectId{} ||
        (aPlayer.cell != aCell && aPlayer.attachedExterior != aCell))
        return false;
    if (!aPlayer.running.process || aPlayer.dead || aPlayer.mounted || aPlayer.paired || aPlayer.knocked ||
        aPlayer.menu == MenuInput::Taken || aPlayer.travelling)
        return false;
    // A busy UI job cannot authorize a new package. Leave an unchanged walk alone until we can read it.
    if (aPlayer.menu == MenuInput::Unavailable && (!aInstalled || aInstalled->form != aPackage))
        return false;
    if (aPlayer.driven && !aDriving)
        return false;
    return aInstalled ? aPlayer.driven && aPlayer.running == *aInstalled : aPlayer.idle;
}

ScreenStepPlan RestoreControls(TakenScreen aTaken, ScreenView aNow, uint32_t aSaved, const ScreenLayers& aLayers)
{
    // 68549 restored these locks before playback saw the first take. Return only those
    // the host owned at capture, and only when the last local or shared hold ends.
    const auto inherited = aSaved & ~aNow.enabled;
    aTaken.controls |= inherited;
    auto release = inherited;
    for (const auto& layer : aLayers)
        if (layer.effect.op == ScreenOp::Controls)
            release &= ~layer.effect.flags;
    return DecideScreenStep(aTaken, aNow, {.op = ScreenOp::Controls, .release = true, .flags = release});
}

ScreenStepPlan DecideScreenStep(TakenScreen aTaken, ScreenView aNow, ScreenEffect aEffect)
{
    switch (aEffect.op)
    {
    case ScreenOp::Controls:
        if (aEffect.release)
        {
            aEffect.flags &= aTaken.controls;
            aTaken.controls &= ~aEffect.flags;
        }
        else
        {
            aEffect.flags &= aNow.enabled;
            aTaken.controls |= aEffect.flags;
        }
        if (!aEffect.flags)
            return {aTaken};
        break;
    case ScreenOp::Perspective:
        if (aEffect.release)
        {
            if (!aTaken.first)
                return {aTaken};
            aEffect.flags = *aTaken.first;
            aTaken.first.reset();
        }
        else if (!aTaken.first)
            aTaken.first = aNow.first;
        if ((aEffect.flags != 0) == aNow.first)
            return {aTaken};
        break;
    case ScreenOp::Driven:
        if (aEffect.release && !aTaken.driven)
            return {aTaken};
        aTaken.driven = !aEffect.release && (aTaken.driven || !aNow.driven);
        if (aEffect.release != aNow.driven)
            return {aTaken};
        break;
    default:
        break;
    }
    return {aTaken, std::move(aEffect)};
}

std::optional<SceneTarget> CameraTarget(ActorLife aBody, const CopyView& aView, std::span<const ActorSource> aSources)
{
    if (const auto it = std::ranges::find(aSources, aBody, &ActorSource::body); it != aSources.end())
        return SceneTarget{.source = *it};
    const auto it = aView.actors.find(aBody.actor);
    if (it == aView.actors.end() || !it->second.ready || !it->second.binding ||
        it->second.binding->world != aView.world || it->second.binding->body != aBody)
        return {};
    return SceneTarget{.copy = it->second.binding};
}
} // namespace Coop
