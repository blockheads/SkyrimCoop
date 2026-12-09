// Actor's movement hooks: placing, its AI update.
#include <HookSwitch.h>
#include <MovementCalls.h>
#include <Hooks/Sides.h>
#include <BSCore/LockOrder.h>
#include <References.h>
#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>
#include <Forms/TESRace.h>
#include <Forms/TESObjectCELL.h>
#include <ExtraData/ExtraDataList.h>
#include <items/Overrides.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <CharacterCalls.h>
#include <PlayerCharacter.h>


namespace
{
// TESObjectREFR::SetPosition (19790), every reference's (its Actor* may be any reference); a copy's place is
// Copy/Movement.cpp's.
struct SetPosition : Hooks::OnNotCopy<19790>
{
    static char Hook(Actor* apThis, NiPoint3& aPosition)
    {
        // A non-actor's move reaches the change funnel (RecordMove).
        if (apThis->formType != Actor::Type)
        {
            const NiPoint3 cBefore = apThis->position;
            const char cResult = Real(apThis, aPosition);
            apThis->RecordMove(apThis->position != cBefore);
            return cResult;
        }

        // Don't interfere with the player, or if we are calling our self
        if (apThis == PlayerCharacter::Get() || ScopedReferencesOverride::IsOverriden())
            return Real(apThis, aPosition);

        const ScopedReferencesOverride recursionGuard;
        apThis->SetPosition(aPosition, false);

        return 1;
    }
};

struct ForceState : Hooks::Detour<37313>
{
    static void Hook(Actor* apThis, const NiPoint3& acPosition, float aX, float aZ, TESObjectCELL* apCell, TESWorldSpace* apWorldSpace, bool aUnkBool)
    {
        /*const auto pNpc = Cast<TESNPC>(apThis->baseForm);
        if (pNpc)
        {
            spdlog::info("For TESNPC: {}, spawn at {} {} {}", pNpc->fullName.value, apPosition->m_x, apPosition->m_y,
                         apPosition->m_z);
        }*/

        // if (apThis != PlayerCharacter::Get())
        //     return;

        return Real(apThis, acPosition, aX, aZ, apCell, apWorldSpace, aUnkBool);
    }
};

// Character::UpdateAI (37347). A copy's is its body's upkeep only (Copy/Movement.cpp).
struct UpdateAI : Hooks::OnOwned<37347>
{
    static void Hook(OwnedRef aOwned, float aDelta)
    {
        // A guest's own NPC stands still until the host spawns its copy (GuestNpcs).
        if (CharacterCalls::IsHeldOnGuest(*aOwned.Get()))
            return;
        Real(aOwned.Get(), aDelta);
    }
};

Hooks::Initializer s_actorMovementHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<UpdateAI>();
        // Every actor's AI runs through it: a lock order there is the engine's unless a copy's runs (Copy/Movement.cpp).
        LockOrder::IgnoreFrames(Hooks::EntryOf<UpdateAI>());
        LockOrder::IgnoreFrames(reinterpret_cast<const void*>(&UpdateAI::Hook));
        Hooks::Install<SetPosition>();
        Hooks::Install<ForceState>();
    });
} // namespace

void MovementCalls::MoveTo(const TESObjectREFR& aReference, TESObjectCELL* apCell, const NiPoint3& acPosition) noexcept
{
    const ScopedReferencesOverride recursionGuard;
    aReference.MoveTo(apCell, acPosition);
}

void MovementCalls::ForcePosition(Actor& aActor, const NiPoint3& acPosition) noexcept
{
    const ScopedReferencesOverride recursionGuard;

    // It just works TM
    aActor.SetPosition(acPosition, true);
}
