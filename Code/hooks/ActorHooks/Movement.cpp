#include <HookSwitch.h>
#include <MovementCalls.h>
#include <Hooks/Sides.h>
#include <References.h>
#include <Forms/TESObjectCELL.h>
#include <items/Overrides.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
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

Hooks::Initializer s_actorMovementHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<SetPosition>();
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
