#include <algorithm>
#include <scenes/rules/Playback.h>

namespace Coop
{
uint32_t PlayerScenePackage(const CopyView& aView)
{
    if (aView.host != aView.here)
        for (const auto& [id, row] : aView.actors)
            if (row.record.player && row.record.owner == aView.host)
            {
                const auto& state = row.record.actor.state;
                return state.scene && !state.dead ? state.package : 0;
            }
    return 0;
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
        if (aEffect.release != aNow.driven && !(aTaken.driven && aEffect.form))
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
