// A destructible's damage and repair: a guest's own damage goes to the host, a repair records its change
// (docs/re/systems/destruction.md).
#include <PlayerHands.h>
#include <TESObjectREFR.h>
#include <core/World.h>
#include <items/Overrides.h>
#include <world/DestructionEvent.h>

#include <ExtraData/ExtraObjectHealth.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/References.h>

namespace
{
float Health(const TESObjectREFR& acObject) noexcept
{
    const auto* pHealth = static_cast<const ExtraObjectHealth*>(acObject.extraData.GetByType(ExtraDataType::ObjectHealth));
    return pHealth ? pHealth->health : -1.f;
}

// TESObjectREFR::DamageObject (19526, vtable 0x42, `(this, damage, allowDestroyed)`): a swing (38628), a projectile,
// an explosion, a script's DamageObject; the health goes in ExtraObjectHealth (BGSDestructibleObjectForm 14158).
struct DamageObject : Hooks::Detour<19526>
{
    static void Hook(TESObjectREFR* apThis, float aDamage, bool aAllowDestroyed)
    {
        // A copy's swing runs its hit frame here too (38603 -> 38628): its owner's game damages, and sends the row.
        if (PlayerHands::CopySwings())
            return;
        const float cBefore = apThis ? Health(*apThis) : -1.f;
        Real(apThis, aDamage, aAllowDestroyed);
        if (apThis && !ScopedHostChangeOverride::IsOverriden() && Health(*apThis) != cBefore)
            World::Post(DestructionEvent{apThis->formID});
    }
};

// TESObjectREFR::ClearDestruction (14181): mends it (a script's ClearDestruction, LumbermillSawScript.Repair, a cell
// reset) and records no change of its own; recorded as its health's change, so the host's funnel sends the row.
struct ClearDestruction : Hooks::Detour<14181>
{
    static void Hook(TESObjectREFR* apThis)
    {
        const float cBefore = apThis ? Health(*apThis) : -1.f;
        Real(apThis);
        if (apThis && Health(*apThis) != cBefore)
            apThis->MarkChanged(TESObjectREFR::CHANGE_REFR_EXTRA_GAME_ONLY);
    }
};

Hooks::Initializer s_destructionHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<DamageObject>();
    Hooks::Install<ClearDestruction>();
});
} // namespace
