#include "SkyrimBridgeInternal.h"
#include <ActorExtension.h>
#include <MovementCalls.h>

void SkyrimBridge::GetActorPosition(uint32_t aFormId, float& aX, float& aY, float& aZ) const noexcept
{
    if (const Actor* pActor = GetActor(aFormId))
    {
        aX = pActor->position.x;
        aY = pActor->position.y;
        aZ = pActor->position.z;
    }
}

bool SkyrimBridge::IsKnockedDown(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    return pActor && !pActor->IsDead() && pActor->actorState.IsKnockedDown();
}

bool SkyrimBridge::IsLyingInRagdoll(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    return pActor && pActor->LiesInRagdoll();
}

bool SkyrimBridge::IsOnGround(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    const auto* pProcess = pActor ? pActor->currentProcess : nullptr;
    const auto* pController = pProcess && pProcess->middleProcess ? pProcess->middleProcess->charController : nullptr;
    return pController && pController->state == bhkCharacterController::kOnGround;
}

bool SkyrimBridge::CapsuleCollides(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    return !pActor || pActor->CapsuleCollides();
}

void SkyrimBridge::SetCapsuleCollision(const CopyActor& acCopy, bool aCollides) noexcept
{
    if (Actor* pActor = GetActor(acCopy.FormId()))
        pActor->SetCapsuleCollision(aCollides);
}

uint8_t SkyrimBridge::BodiesLayer(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    return pActor ? pActor->BodiesLayer() : 0;
}

bool SkyrimBridge::GraphsStepPhysics(uint32_t aFormId) const noexcept
{
    // Without graphs, as the engine leaves them: stepping.
    const Actor* pActor = GetActor(aFormId);
    return !pActor || ::GraphsStepPhysics(*pActor).value_or(true);
}

void SkyrimBridge::SetCopyPhysics(const CopyActor& acCopy, uint8_t aBodiesLayer, bool aGraphsStep) noexcept
{
    // Not while those bodies are its own ragdoll's (ReplayState::TakesOwnerBodies).
    Actor* pActor = GetActor(acCopy.FormId());
    if (!pActor)
        return;
    const bool cDying = pActor->IsDead() ||
                        ReplayState::PoseHeld(World::FrameTick(), ExtensionOf(*pActor)->PoseHeldUntil.load(std::memory_order_relaxed), false);
    if (!ReplayState::TakesOwnerBodies(pActor->LiesInRagdoll(), pActor->actorState.GetKnockState(), pActor->IsInKillMove(), cDying))
        return;
    if (!aGraphsStep)
        SetGraphsStepPhysics(*pActor, false);
    // Linked to a mount, its bodies take the mount's collision group, as its owner's do (SeatRider 40358): in its own
    // group the horse climbed onto them and slid 70 units off (player-mount.md).
    MovementCalls::SetBodiesLayer(*pActor, aBodiesLayer, GetActor(GetActorMount(acCopy.FormId())));
    if (aGraphsStep)
        SetGraphsStepPhysics(*pActor, true);
}

void SkyrimBridge::GetActorRotation(uint32_t aFormId, float& aX, float& aY, float& aZ) const noexcept
{
    if (const Actor* pActor = GetActor(aFormId))
    {
        aX = pActor->rotation.x;
        aY = pActor->rotation.y;
        aZ = pActor->rotation.z;
    }
}

uint32_t SkyrimBridge::GetActorParentCellFormId(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    if (!pActor || !pActor->parentCell)
        return 0;
    return pActor->parentCell->formID;
}

uint32_t SkyrimBridge::GetActorWorldSpaceFormId(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    if (!pActor)
        return 0;
    const auto* pWS = pActor->GetWorldSpace();
    return pWS ? pWS->formID : 0;
}

bool SkyrimBridge::IsActorCellAttached(uint32_t aFormId) const noexcept
{
    const Actor* pActor = GetActor(aFormId);
    return pActor && pActor->parentCell && pActor->parentCell->IsValid();
}

