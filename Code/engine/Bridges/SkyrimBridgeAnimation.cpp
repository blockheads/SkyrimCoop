// SkyrimBridge: an actor's graph and actions (IActorAnimation).
#include "SkyrimBridgeInternal.h"
#include <AnimationCalls.h>
#include <ActorExtension.h>

bool SkyrimBridge::IsAnimationGraphReady(uint32_t aFormId) const noexcept
{
    Actor* pActor = GetActor(aFormId);
    return pActor && EngineVirtual(pActor->animationGraphHolder).IsReady();
}

std::string SkyrimBridge::SaveActorGraphState(uint32_t aFormId) const noexcept
{
    std::string state;
    if (const Actor* pActor = GetActor(aFormId))
        pActor->SaveAnimationGraphState(state);
    return state;
}

bool SkyrimBridge::LoadActorGraphState(const CopyActor& acCopy, const std::string& acState) noexcept
{
    BridgeTrail::Record("LoadActorGraphState", acCopy.FormId());
    const Actor* pActor = GetActor(acCopy.FormId());
    return pActor && AnimationCalls::LoadAnimationGraphState(*pActor, acState);
}

ActionEvent SkyrimBridge::GetActorLatestAnimation(uint32_t aFormId) const noexcept
{
    Actor* pActor = GetActor(aFormId);
    if (!pActor)
        return {};
    return ExtensionOf(*pActor)->LatestAnimation.Read();
}

