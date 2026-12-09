// TESObjectREFR's world hooks: activation, moves and turns, locks, enabling, scripted animations.
#include <animation/ReplayState.h>

#include <References.h>
#include <WorldCalls.h>
#include <items/Overrides.h>
#include <HiddenCopies.h>

#include <core/World.h>
#include <physics/BodyService.h>
#include <world/ActivateEvent.h>
#include <animation/ScriptAnimationEvent.h>
#include <world/LockChangeEvent.h>
#include <characters/ReferenceJumpEvent.h>

#include <ExtraData/ExtraDataList.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESWorldSpace.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Functions/Interface.h>
#include <Functions/References.h>
#include <PlayerCharacter.h>
#include <ActorExtension.h>


namespace
{
thread_local bool s_cancelAnimationWaitEvent = false;

struct PlayAnimationAndWait : Hooks::Detour<56206>
{
    static bool Hook(void* apThis, uint32_t auiStackID, TESObjectREFR* apSelf, BSFixedString* apAnimation, BSFixedString* apEventName)
    {
        spdlog::debug("Animation: {}, EventName: {}", apAnimation->AsAscii(), apEventName->AsAscii());

        // Sent by every game, passed on from the host's only (HostAuthority::OnScriptAnimation).
        if (!s_cancelAnimationWaitEvent && !ScopedHostChangeOverride::IsOverriden() && (apSelf->formID < 0xFF000000))
            World::Post(ScriptAnimationEvent(apSelf->formID, apAnimation->AsAscii(), apEventName->AsAscii()));

        return Real(apThis, auiStackID, apSelf, apAnimation, apEventName);
    }
};

thread_local bool s_cancelAnimationEvent = false;

struct PlayAnimation : Hooks::Detour<56205>
{
    static bool Hook(void* apThis, uint32_t auiStackID, TESObjectREFR* apSelf, BSFixedString* apEventName)
    {
        spdlog::debug("EventName: {}", apEventName->AsAscii());

        if (!s_cancelAnimationEvent && !ScopedHostChangeOverride::IsOverriden() && (apSelf->formID < 0xFF000000))
            World::Post(ScriptAnimationEvent(apSelf->formID, std::string{}, apEventName->AsAscii()));

        return Real(apThis, auiStackID, apSelf, apEventName);
    }
};

struct Activate : Hooks::Detour<19796>
{
    static bool Hook(TESObjectREFR* apThis, TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* apObjectToGet, int32_t aCount, char aDefaultProcessing)
    {
        // Another game's player holds it: its holder's alone, this game's player may not take it (Exclusive holds).
        if (apActivator && apActivator == PlayerCharacter::Get())
            if (const auto* pBodies = World::Get().ctx().find<BodyService>(); pBodies && pBodies->HeldElsewhere(apThis->formID))
                return false;
        Actor* pActivator = Cast<Actor>(apActivator);
        const bool cIsDoor = apThis->baseForm->formType == FormType::Door;

        // An actor's activation (not a book's: only reading one removes it from the cell), or a script's on a door
        // (by a reference: only the host's are passed on, HostAuthority::OnActivate).
        if (apActivator && !ScopedHostChangeOverride::IsOverriden() && (pActivator ? apThis->baseForm->formType != FormType::Book : cIsDoor))
        {
            const auto cOpenState = cIsDoor ? apThis->GetOpenState() : TESObjectREFR::kNone;
            ActivateEvent evt;
            evt.ObjectFormId = apThis->formID;
            evt.ActivatorFormId = apActivator->formID;
            evt.ByReference = !pActivator;
            const TESObjectCELL* pCell = apThis->GetParentCellEx();
            evt.ObjectParentCellFormId = pCell ? pCell->formID : 0;
            evt.PreActivationOpenStateValue = static_cast<uint8_t>(cOpenState);
            // Picked before the engine's own pick moves it (17420, this game's player only).
            if (apActivator == PlayerCharacter::Get())
                evt.FurnitureEvent = apThis->PickActivatorFurnitureEvent(*pActivator, aDefaultProcessing);
            World::Post(evt);
        }

        // A door or container the player opens with its key unlocks inside (TESObjectDOOR/CONT::Activate).
        if (apActivator && apActivator == PlayerCharacter::Get())
        {
            const ScopedPlayerLockOverride _;
            return Real(apThis, apActivator, aUnk1, apObjectToGet, aCount, aDefaultProcessing);
        }
        return Real(apThis, apActivator, aUnk1, apObjectToGet, aCount, aDefaultProcessing);
    }

    // Skyrim's own activation, past this hook: not told (TESObjectREFR::Activate).
    static bool Plain(TESObjectREFR* apThis, TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* apObjectToGet, int32_t aCount, char aDefaultProcessing)
    {
        return Real(apThis, apActivator, aUnk1, apObjectToGet, aCount, aDefaultProcessing);
    }
};

// An actor put somewhere at once jumps there on the other games too (CharacterService, Movement::Teleported).
void RaiseJump(TESObjectREFR* apThis) noexcept
{
    if (apThis && Cast<Actor>(apThis))
        World::Post(ReferenceJumpEvent{apThis->formID});
}

// TESObjectREFR::MoveTo_Impl (56626: a script's MoveTo, SetPosition and SetAngle), the console's setpos and setangle
// (22053, 22054). Their callers read no result.
struct MoveTo : Hooks::Detour<56626>
{
    static void Hook(TESObjectREFR* apThis, const uint32_t& acTargetHandle, TESObjectCELL* apCell, TESWorldSpace* apWorldSpace, const NiPoint3& acPosition, const NiPoint3& acRotation)
    {
        Real(apThis, acTargetHandle, apCell, apWorldSpace, acPosition, acRotation);
        RaiseJump(apThis);
    }
};

struct SetPositionOnAxis : Hooks::Detour<22053>
{
    static void Hook(TESObjectREFR* apThis, char aAxis, float aValue)
    {
        Real(apThis, aAxis, aValue);
        RaiseJump(apThis);
    }
};

struct SetAngleOnAxis : Hooks::Detour<22054>
{
    static void Hook(TESObjectREFR* apThis, char aAxis, float aValue)
    {
        Real(apThis, aAxis, aValue);
        RaiseJump(apThis);
    }
};

struct RotateX : Hooks::Detour<19787>
{
    static void Hook(TESObjectREFR* apThis, float aAngle)
    {
        if (apThis->formType == Actor::Type)
        {
            const auto pActor = static_cast<Actor*>(apThis);
            // We don't allow remotes to move
            if (ExtensionOf(*pActor)->IsCopy())
                return;
        }

        const float cBefore = apThis->rotation.x;
        Real(apThis, aAngle);
        apThis->RecordMove(apThis->rotation.x != cBefore);
    }

    // Skyrim's own turn, past this hook (TESObjectREFR::SetRotation).
    static void Plain(TESObjectREFR* apThis, float aAngle)
    {
        Real(apThis, aAngle);
    }
};

struct RotateY : Hooks::Detour<19788>
{
    static void Hook(TESObjectREFR* apThis, float aAngle)
    {
        if (apThis->formType == Actor::Type)
        {
            const auto pActor = static_cast<Actor*>(apThis);
            // We don't allow remotes to move
            if (ExtensionOf(*pActor)->IsCopy())
                return;
        }

        const float cBefore = apThis->rotation.y;
        Real(apThis, aAngle);
        apThis->RecordMove(apThis->rotation.y != cBefore);
    }

    // Skyrim's own turn, past this hook (TESObjectREFR::SetRotation).
    static void Plain(TESObjectREFR* apThis, float aAngle)
    {
        Real(apThis, aAngle);
    }
};

struct RotateZ : Hooks::Detour<19789>
{
    static void Hook(TESObjectREFR* apThis, float aAngle)
    {
        if (apThis->formType == Actor::Type)
        {
            const auto pActor = static_cast<Actor*>(apThis);
            // We don't allow remotes to move, but where we let the engine (a copy lying in its ragdoll: HookTransformDelta;
            // seated on a mount: its REFRSyncController 20318)
            if (ExtensionOf(*pActor)->IsCopy() && !ScopedReferencesOverride::IsOverriden() &&
                !ReplayState::CopyTakesEnginePlace(false, pActor->extraData.Contains(ExtraDataType::Interaction),
                                                   pActor->actorState.GetSitSleepState()))
                return;
        }

        const float cBefore = apThis->rotation.z;
        Real(apThis, aAngle);
        apThis->RecordMove(apThis->rotation.z != cBefore);
    }

    // Skyrim's own turn, past this hook (TESObjectREFR::SetRotation).
    static void Plain(TESObjectREFR* apThis, float aAngle)
    {
        Real(apThis, aAngle);
    }
};

struct LockChange : Hooks::Detour<19512>
{
    static void Hook(TESObjectREFR* apThis)
    {
        Real(apThis);
        if (ScopedHostChangeOverride::IsOverriden())
            return;
        const auto* pLock = apThis->GetLock();
        const bool cByPlayer = ScopedPlayerLockOverride::IsOverriden();
        if(pLock)
            World::Post(LockChangeEvent(apThis->formID, pLock->IsLocked(), pLock->lockLevel, cByPlayer));
        else
            World::Post(LockChangeEvent(apThis->formID, false, 0, cByPlayer));
    }

    // Skyrim's own lock change, past this hook: not told (TESObjectREFR::LockChange).
    static void Plain(TESObjectREFR* apThis)
    {
        Real(apThis);
    }
};

// LockpickingMenu::Unlock (51968, `void (LockpickingMenu*)`): the player's lockpick opened it.
struct LockpickUnlock : Hooks::Detour<51968>
{
    static void Hook(void* apThis)
    {
        const ScopedPlayerLockOverride _;
        Real(apThis);
    }
};

// TESObjectREFR::SetAngle (19786, `void (TESObjectREFR*, const NiPoint3&)`): its move reaches the funnel (RecordMove).
struct SetAngle : Hooks::Detour<19786>
{
    static void Hook(TESObjectREFR* apThis, const NiPoint3& acAngle)
    {
        const NiPoint3 cBefore = apThis->rotation;
        Real(apThis, acAngle);
        apThis->RecordMove(apThis->rotation != cBefore);
    }
};

// A hidden copy's enables refused (copy-lifecycle.md): Enable 19800, and SetDisabled 14646 for the raw ones (20271).
// By form id only: SetDisabled also runs on forms still loading.
struct Enable : Hooks::Detour<19800>
{
    static void Hook(TESObjectREFR* apThis, bool aResetInventory)
    {
        if (apThis && HiddenCopies::Contains(apThis->formID))
            return;
        Real(apThis, aResetInventory);
    }
};

struct SetDisabled : Hooks::Detour<14646>
{
    static bool Hook(TESForm* apThis, bool aDisabled)
    {
        if (!aDisabled && apThis && HiddenCopies::Contains(apThis->formID))
            return true;
        return Real(apThis, aDisabled);
    }
};

Hooks::Initializer s_objectReferenceWorldHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<LockChange>();
        Hooks::Install<RotateX>();
        Hooks::Install<RotateY>();
        Hooks::Install<RotateZ>();
        Hooks::Install<Activate>();
        Hooks::Install<MoveTo>();
        Hooks::Install<SetPositionOnAxis>();
        Hooks::Install<SetAngleOnAxis>();
        Hooks::Install<PlayAnimationAndWait>();
        Hooks::Install<PlayAnimation>();
        Hooks::Install<LockpickUnlock>();
        Hooks::Install<SetAngle>();
        Hooks::Install<Enable>();
        Hooks::Install<SetDisabled>();
    });
} // namespace

void WorldCalls::SetRotation(TESObjectREFR& aReference, float aX, float aY, float aZ) noexcept
{
    ::RotateX::Plain(&aReference, aX);
    ::RotateY::Plain(&aReference, aY);
    ::RotateZ::Plain(&aReference, aZ);
}

void WorldCalls::LockChange(TESObjectREFR& aReference) noexcept
{
    ::LockChange::Plain(&aReference);
}

bool WorldCalls::Activate(TESObjectREFR& aReference, TESObjectREFR* apActivator, uint8_t aUnk1, TESBoundObject* aObjectToGet, int32_t aCount,
                          char aDefaultProcessing) noexcept
{
    const ScopedActivateOverride _;

    return ::Activate::Plain(&aReference, apActivator, aUnk1, aObjectToGet, aCount, aDefaultProcessing);
}
