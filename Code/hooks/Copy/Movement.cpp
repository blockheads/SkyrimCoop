// A copy's movement: its engine steps it onto its owner's place and keeps its body's upkeep, nothing more.
#include <AI/AIProcess.h>
#include <Actor.h>
#include <ActorExtension.h>
#include <BSCore/LockOrder.h>
#include <DeathCalls.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESRace.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/References.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Misc/MiddleProcess.h>
#include <ExtraData/ExtraDataList.h>
#include <animation/ReplayState.h>
#include <References.h>
#include <animation/ReplayState.h>
#include <items/Overrides.h>
#include <movement/CopyStep.h>
#include <MovementCalls.h>

namespace
{
// A copy's step (Actor::Move). Out of line: a lock order its Move starts stays ours on the checker's stacks
// (LockOrder::IgnoreFrames below).
__declspec(noinline) static void StepCopy(Actor* apThis, const ActorExtension* apExtension, float aDelta)
{
    if (!apExtension->HasCopyGoal || aDelta <= 0.f)
        return;
    const NiPoint3 cGoal(glm::vec3(apExtension->CopyGoal[0], apExtension->CopyGoal[1], apExtension->CopyGoal[2]));
    const auto* pProcess = apThis->currentProcess;
    const bool cCanStep = pProcess && pProcess->middleProcess && pProcess->middleProcess->charController &&
                          apThis->parentCell && apThis->parentCell->IsFullyLoaded();
    if (!cCanStep)
    {
        MovementCalls::ForcePosition(*apThis, cGoal);
        return;
    }
    const glm::vec3 cLocal = CopyStep::Translation(
        {cGoal.x - apThis->position.x, cGoal.y - apThis->position.y, cGoal.z - apThis->position.z}, apThis->rotation.z);
    apThis->Move(aDelta, NiPoint3(cLocal));
}

// Actor::ApplyMovement (37356): a copy runs none of its decisions, only its engine's step onto its owner's place
// (Actor::Move, so its capsule collides and pushes: docs/re/systems/actor-movement.md).
struct ApplyMovement : Hooks::OnCopy<37356>
{
    static void Hook(CopyRef aCopy, float aDelta)
    {
        StepCopy(aCopy.Get(), ExtensionOf(*aCopy.Get()), aDelta);
    }
};

// Character::UpdateCellAttachment (37352): loads/unloads 3D as the actor's cell attaches.
using TUpdateCellAttachment = void(Actor*);

TUpdateCellAttachment* UpdateCellAttachment = nullptr;

// Character::UpdateVoiceTimer (37752): counts the voice line down and marks it ended.
using TUpdateVoiceTimer = void(Actor*, bool aForceEnd);

TUpdateVoiceTimer* UpdateVoiceTimer = nullptr;

// Character::CalculateEssentialProtected (37227): kEssential/kProtected.
using TCalculateEssentialProtected = void(Actor*);

TCalculateEssentialProtected* CalculateEssentialProtected = nullptr;

// AIProcess::GetLipData (39373), AIProcess::UpdateLipSyncGraph (39377): mouth movement of races
// without a FaceGen head (dragons).
using TGetLipData = void*(AIProcess*);

TGetLipData* GetLipData = nullptr;

using TUpdateLipSyncGraph = void(AIProcess*, void* apLipData, Actor* apActor);

TUpdateLipSyncGraph* UpdateLipSyncGraph = nullptr;

// A copy's part of UpdateAI: its body's upkeep only. Not inlined: the hook's entry is a pass-through
// (ActorHooks/Movement.cpp).
__declspec(noinline) void UpdateCopyAI(Actor* apThis)
{
    // UpdateAI's own early return.
    if (!(apThis->flags1 & Actor::kProcessMe) || apThis->IsDisabled())
        return;

    UpdateVoiceTimer(apThis, false);
    apThis->UpdateSoundCallback(false);

    // Copies die with their owner, never from their own health (as skymp keeps its remote actors).
    if (!apThis->IsDead())
    {
        const auto* pMiddle = apThis->currentProcess ? apThis->currentProcess->middleProcess : nullptr;
        if (ReplayState::ClipKills(ExtensionOf(*apThis)->DiesByClip.load(std::memory_order_acquire), pMiddle ? pMiddle->deferredKill : 0))
            DeathCalls::KillByClip(*apThis);
        else
            apThis->StartDeferredKill();
    }
    else if (ActorState::LifeStateOf(apThis->actorState.flags1) == ActorState::kLifeDying && apThis->LiesInRagdoll() &&
             !apThis->IsInKillMove())
    {
        // Copies skip native death upkeep; a ragdoll must leave kDying before NPC activation permits looting.
        ENGINE_FUNCTION(s_setLifeState, 37612);
        s_setLifeState(apThis, ActorState::kLifeDead);
    }

    AIProcess* pProcess = apThis->currentProcess;
    if (pProcess && pProcess->processLevel == 0)
    {
        CalculateEssentialProtected(apThis);
        if (void* pLipData = GetLipData(pProcess);
            pLipData && apThis->race && !(apThis->race->raceFlags & TESRace::kFaceGenHead))
            UpdateLipSyncGraph(pProcess, pLipData, apThis);
    }

    // UpdateAI does this last, below high process.
    if (apThis->baseForm && (!pProcess || pProcess->processLevel != 0))
        UpdateCellAttachment(apThis);
}

// Character::UpdateAI (37347): a copy skips it but runs its body's upkeep (docs/re/systems/actor-ai-and-copies.md).
struct UpdateAI : Hooks::OnCopy<37347>
{
    static void Hook(CopyRef aCopy, float)
    {
        UpdateCopyAI(aCopy.Get());
    }
};

// Actor's BSTEventSink<BSTransformDeltaEvent>::ProcessEvent (37996): its graph's root motion, and an actor in its
// ragdoll kept on it (its controller, SetRotationZ, SetPosition). A copy lying in its ragdoll is let through, as its
// owner is: moved anywhere else in the frame, its skeleton shows its old pose at the new place (physics-sync.md). The
// actor is the sink's, not an argument, so the hook makes its token.
struct TransformDelta : Hooks::Detour<37996>
{
    static uint32_t Hook(void* apSink, const void* apEvent, void* apSource)
    {
        auto* pActor = reinterpret_cast<Actor*>(static_cast<uint8_t*>(apSink) - offsetof(Actor, tdEvent));
        if (const auto cSide = SideOf(pActor);
            cSide && std::holds_alternative<CopyRef>(*cSide) && pActor->LiesInRagdoll())
        {
            const ScopedReferencesOverride engineMoves;
            return Real(apSink, apEvent, apSource);
        }
        return Real(apSink, apEvent, apSource);
    }
};

// TESObjectREFR::SetRotationX/Y (19787, 19788): a copy turns only by the sync.
struct RotateX : Hooks::OnCopy<19787>
{
    static void Hook(CopyRef, float) {}
};

struct RotateY : Hooks::OnCopy<19788>
{
    static void Hook(CopyRef, float) {}
};

// TESObjectREFR::SetRotationZ (19789): only where its engine turns it (lying in its ragdoll: TransformDelta; seated on
// a mount: its REFRSyncController 20318).
struct RotateZ : Hooks::OnCopy<19789>
{
    static void Hook(CopyRef aCopy, float aAngle)
    {
        if (!ScopedReferencesOverride::IsOverriden() &&
            !ReplayState::CopyTakesEnginePlace(false, aCopy->extraData.Contains(ExtraDataType::Interaction), aCopy->actorState.GetSitSleepState()))
            return;
        const float cBefore = aCopy->rotation.z;
        Real(aCopy.Get(), aAngle);
        aCopy->RecordMove(aCopy->rotation.z != cBefore);
    }
};

// TESObjectREFR::SetPosition (19790): a copy is placed by the sync, except while its engine steps it (its controller's
// place written back after the physics step) or its seat carries it (its REFRSyncController, 20318).
struct SetPosition : Hooks::OnCopy<19790>
{
    static char Hook(CopyRef aCopy, NiPoint3& aPosition)
    {
        if (ScopedReferencesOverride::IsOverriden())
            return Real(aCopy.Get(), aPosition);
        const auto* pExtension = ExtensionOf(*aCopy.Get());
        if (!ReplayState::CopyTakesEnginePlace(pExtension->HasCopyGoal, aCopy->extraData.Contains(ExtraDataType::Interaction),
                                               aCopy->actorState.GetSitSleepState()))
            return 1;
        const ScopedReferencesOverride recursionGuard;
        // Its controller's place, at its owner's height on its owner's place (CopyStep::RestHeight): the reference
        // only (no warp), so its capsule rests where it does.
        NiPoint3 place = aPosition;
        if (pExtension->HasCopyGoal)
            place.z = CopyStep::RestHeight({place.x, place.y, place.z}, {pExtension->CopyGoal[0], pExtension->CopyGoal[1], pExtension->CopyGoal[2]});
        aCopy->SetPosition(place, false);
        return 1;
    }
};

Hooks::Initializer s_copyMovementHooks([] {
    const HookGate cGate(__FILE__);
    ENGINE_FUNCTION(s_updateCellAttachment, 37352);
    UpdateCellAttachment = s_updateCellAttachment.Get();
    ENGINE_FUNCTION(s_updateVoiceTimer, 37752);
    UpdateVoiceTimer = s_updateVoiceTimer.Get();
    ENGINE_FUNCTION(s_calculateEssentialProtected, 37227);
    CalculateEssentialProtected = s_calculateEssentialProtected.Get();
    ENGINE_FUNCTION(s_getLipData, 39373);
    GetLipData = s_getLipData.Get();
    ENGINE_FUNCTION(s_updateLipSyncGraph, 39377);
    UpdateLipSyncGraph = s_updateLipSyncGraph.Get();
    Hooks::Install<ApplyMovement>();
    Hooks::Install<UpdateAI>();
    // Every actor's movement step (pathing locks): the engine's; a copy's step is StepCopy.
    LockOrder::IgnoreFrames(Hooks::EntryOf<ApplyMovement>());
    Hooks::Install<TransformDelta>();
    Hooks::Install<RotateX>();
    Hooks::Install<RotateY>();
    Hooks::Install<RotateZ>();
    Hooks::Install<SetPosition>();
});
} // namespace
