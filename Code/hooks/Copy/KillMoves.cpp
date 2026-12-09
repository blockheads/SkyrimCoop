// A kill move on another game's actor in Skyrim (sync/copy/KillMoves decides): the pair yielded, the plain swing,
// the victim's queued kill (docs/re/systems/kill-moves.md).
#include <Bridges/SkyrimBridgeInternal.h>
#include <Bridges/BodyReads.h>

bool SkyrimBridge::ActorKillQueued(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    return pActor && pActor->KillQueued();
}

std::vector<std::pair<uint8_t, BodyRead>> SkyrimBridge::ReadActorRagdoll(uint32_t aFormId) noexcept
{
    const Actor* pActor = GetActor(aFormId);
    std::vector<std::pair<uint8_t, BodyRead>> reads;
    if (!pActor)
        return reads;
    const auto cBodies = RagdollBodiesOf(*pActor); // none without a graph or ragdoll
    for (size_t i = 0; i < cBodies.size(); ++i)
        if (BodyRead read; cBodies[i] && ReadBody(*cBodies[i], read))
            reads.emplace_back(static_cast<uint8_t>(i), read);
    return reads;
}

void SkyrimBridge::ActorYieldPair(const OwnedActor& acOwn, uint32_t aCopyFormId) noexcept
{
    BridgeTrail::Record("ActorYieldPair", acOwn.FormId(), aCopyFormId);
    Actor* pOwn = GetActor(acOwn.FormId());
    Actor* pCopy = GetActor(aCopyFormId);
    if (pOwn && pCopy)
        AnimationBody::YieldPair(World::Get(), pCopy, pOwn);
}

bool SkyrimBridge::ActorPerformPlainly(const OwnedActor& acActor, uint32_t aActionId) noexcept
{
    BridgeTrail::Record("ActorPerformPlainly", acActor.FormId(), aActionId);
    Actor* pActor = GetActor(acActor.FormId());
    return pActor && pActor->PerformPlainly(Cast<BGSAction>(TESForm::GetById(aActionId)));
}
