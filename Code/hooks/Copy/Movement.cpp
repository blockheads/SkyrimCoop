#include <Actor.h>
#include <ActorExtension.h>
#include <Forms/TESObjectCELL.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/References.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <ExtraData/ExtraDataList.h>
#include <References.h>
#include <animation/ReplayState.h>
#include <items/Overrides.h>
#include <movement/CopyStep.h>

namespace
{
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
    Hooks::Install<TransformDelta>();
    Hooks::Install<RotateX>();
    Hooks::Install<RotateY>();
    Hooks::Install<RotateZ>();
    Hooks::Install<SetPosition>();
});
} // namespace
