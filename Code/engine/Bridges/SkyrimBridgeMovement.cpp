// SkyrimBridge: where an actor is and how its copy is moved (IActorMovement).
#include "SkyrimBridgeInternal.h"
#include <WorldCalls.h>
#include <MovementCalls.h>
#include <ActorExtension.h>

void SkyrimBridge::MoveActorTo(uint32_t aFormId, uint32_t aCellId, float aX, float aY, float aZ) noexcept
{
    BridgeTrail::Record("MoveActorTo", aFormId, aCellId);
    Actor* pActor = GetActor(aFormId);
    TESObjectCELL* pCell = Cast<TESObjectCELL>(TESForm::GetById(aCellId));
    if (pActor && pCell)
    {
        NiPoint3 pos;
        pos.x = aX;
        pos.y = aY;
        pos.z = aZ;
        // The goal is the place it leaves: the movement job would step it back there (37356). Before the move, which
        // can delete the actor.
        if (auto* pExtension = ExtensionOf(*pActor); pExtension && pExtension->IsCopy())
            pExtension->HasCopyGoal = false;
        MovementCalls::MoveTo(*pActor, pCell, pos);
    }
}

void SkyrimBridge::SetActorRotation(uint32_t aFormId, float aX, float aZ) noexcept
{
    BridgeTrail::Record("SetActorRotation", aFormId);
    if (auto* pActor = GetActor(aFormId))
        WorldCalls::SetRotation(*pActor, aX, 0.f, aZ);
}

bool SkyrimBridge::ApplyRemoteMovement(const CopyActor& acCopy, const std::array<float, 3>& aPosition,
    const std::array<float, 3>& aRotation, float aDirection, CopyMove aMove) noexcept
{
    BridgeTrail::Record("ApplyRemoteMovement", acCopy.FormId());
    auto* actor = GetActor(acCopy.FormId());
    if (!actor) return false;
    NiPoint3 position;
    position.x = aPosition[0];
    position.y = aPosition[1];
    position.z = aPosition[2];
    // A copy lying in its ragdoll is kept on it by the engine in its graph update, as its owner (HookTransformDelta).
    const CopyMove cMove = actor->LiesInRagdoll() ? CopyMove::Leave : aMove;
    const bool cPlace = cMove != CopyMove::Leave;
    // Stepped in its movement job (HookApplyMovement), which places it when its engine cannot step it.
    auto* pExtension = ExtensionOf(*actor);
    pExtension->HasCopyGoal = cMove == CopyMove::Step;
    std::ranges::copy(aPosition, pExtension->CopyGoal);
    if (cMove == CopyMove::Place)
        MovementCalls::ForcePosition(*actor, position);
    if (actor->currentProcess && actor->currentProcess->middleProcess)
        actor->currentProcess->middleProcess->direction = aDirection;
    if (cPlace)
        WorldCalls::SetRotation(*actor, aRotation[0], aRotation[1], aRotation[2]);
    return true;
}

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

