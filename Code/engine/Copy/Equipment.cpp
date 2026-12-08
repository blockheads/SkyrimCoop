// A copy's equipment: it wears and holds what its owner does. Only our calls pass (ScopedEquipOverride); its own
// engine's choices would differ.
#include <Actor.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Interface/ItemMenuWatch.h>
#include <items/Overrides.h>
#include <HookSwitch.h>
#include <Functions/Core.h>

namespace
{
// ActorEquipManager::EquipObject's worker (38929).
struct Equip : Hooks::OnCopy<38929>
{
    static void* Hook(EquipManager* apThis, CopyRef aCopy, TESForm* apItem, EquipData* apData)
    {
        const bool cOurs = ScopedEquipOverride::IsOverriden();
        spdlog::info("Copy {:X} equip {:X}: {}", aCopy->formID, apItem->formID, cOurs ? "ours" : "the engine's, refused");
        if (!cOurs)
            return nullptr;
        const ScopedUnequipOverride _;
        return Real(apThis, aCopy.Get(), apItem, apData);
    }
};

// ActorEquipManager::UnequipObject's worker (38934): ours, and an item that leaves the copy (refused, the game would
// retry forever).
struct UnEquip : Hooks::OnCopy<38934>
{
    static void* Hook(EquipManager* apThis, CopyRef aCopy, TESForm* apItem, EquipData* apData)
    {
        const bool cRemoved = ScopedInventoryOverride::IsOverriden() || ScopedItemRemovalOverride::IsOverriden();
        spdlog::info("Copy {:X} unequip {:X}: {}", aCopy->formID, apItem->formID,
                     ScopedEquipOverride::IsOverriden() ? "ours" : cRemoved ? "ours (item removed)" : "the engine's, refused");
        if (!ScopedEquipOverride::IsOverriden() && !cRemoved)
            return nullptr;
        spdlog::debug("UnEquipHook, actor: {:X}", aCopy->formID);
        const ItemMenuWatch::Change cChange(aCopy.Get()); // its unequip can merge and free a worn list (16067)
        return Real(apThis, aCopy.Get(), apItem, apData);
    }
};

// Spells (38928, 38933) and shouts (38930, 38935): its hands follow its owner's.
struct EquipSpell : Hooks::OnCopy<38928>
{
    static void* Hook(EquipManager* apThis, CopyRef aCopy, TESForm* apSpell, MagicEquipData* apData)
    {
        if (!ScopedEquipOverride::IsOverriden())
            return nullptr;
        const ScopedUnequipOverride _;
        return Real(apThis, aCopy.Get(), apSpell, apData);
    }
};

struct UnEquipSpell : Hooks::OnCopy<38933>
{
    static void* Hook(EquipManager* apThis, CopyRef aCopy, TESForm* apSpell, MagicEquipData* apData)
    {
        return ScopedEquipOverride::IsOverriden() ? Real(apThis, aCopy.Get(), apSpell, apData) : nullptr;
    }
};

struct EquipShout : Hooks::OnCopy<38930>
{
    static void* Hook(EquipManager* apThis, CopyRef aCopy, TESForm* apShout, ShoutEquipData* apData)
    {
        if (!ScopedEquipOverride::IsOverriden())
            return nullptr;
        const ScopedUnequipOverride _;
        return Real(apThis, aCopy.Get(), apShout, apData);
    }
};

struct UnEquipShout : Hooks::OnCopy<38935>
{
    static void* Hook(EquipManager* apThis, CopyRef aCopy, TESForm* apShout, ShoutEquipData* apData)
    {
        return ScopedEquipOverride::IsOverriden() ? Real(apThis, aCopy.Get(), apShout, apData) : nullptr;
    }
};

Hooks::Initializer s_copyEquipmentHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<Equip>();
        Hooks::Install<UnEquip>();
        Hooks::Install<EquipSpell>();
        Hooks::Install<UnEquipSpell>();
        Hooks::Install<EquipShout>();
        Hooks::Install<UnEquipShout>();
    });
} // namespace
