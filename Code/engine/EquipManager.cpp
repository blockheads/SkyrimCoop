#include <Interface/ItemMenuWatch.h>
#include <EquipManager.h>
#include <Hooks/Sides.h>
#include <References.h>
#include <WornStacks.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <items/Overrides.h>

#include <items/EquipmentChangeEvent.h>

#include <core/World.h>

#include <Forms/TESAmmo.h>
#include <AI/AIProcess.h>
#include <Misc/MiddleProcess.h>
#include <DefaultObjectManager.h>
#include <HookSwitch.h>
#include <Functions/Core.h>

namespace
{
struct BGSEquipSlot : TESForm
{
};

} // namespace

struct EquipData
{
    ExtraDataList* pExtraDataList; // 0
    int32_t count;                 // 8
    BGSEquipSlot* pSlot;           // 10
    BGSEquipSlot* pSlotToReplace;  // 18
    bool bQueueEquip;
    bool bForceEquip;
    bool bPlaySound;
    bool bApplyNow;
    bool bUnk1;
};
static_assert(sizeof(EquipData) == 0x28);

struct MagicEquipData
{
    BGSEquipSlot* pEquipSlot;
    bool bQueueEquip;
    bool bForceEquip;
};
static_assert(sizeof(MagicEquipData) == 0x10);

struct ShoutEquipData
{
    void* pUnk1;
    bool bUnk2;
};
static_assert(sizeof(MagicEquipData) == 0x10);

EquipManager* EquipManager::Get() noexcept
{
    POINTER_SKYRIMSE(EquipManager*, s_singleton, 400636);

    return *s_singleton.Get();
}

void* EquipManager::Equip(Actor* apActor, TESForm* apItem, ExtraDataList* apExtraDataList, int aCount, TESForm* apSlot, bool abQueueEquip, bool abForceEquip, bool abPlaySound, bool abApplyNow)
{
    ENGINE_FUNCTION(s_equipFunc, 38894);

    const ScopedEquipOverride equipOverride;

    spdlog::debug("Call Actor[{:X}]::Equip(), item id: {:X}, extra data? {}, count: {}", apActor->formID, apItem->formID, apExtraDataList != nullptr, aCount);

    return s_equipFunc(this, apActor, apItem, apExtraDataList, aCount, apSlot, abQueueEquip, abForceEquip, abPlaySound, abApplyNow);
}

void* EquipManager::UnEquip(Actor* apActor, TESForm* apItem, ExtraDataList* apExtraDataList, int aCount, TESForm* apSlot, bool abQueueEquip, bool abForceEquip, bool abPlaySound, bool abApplyNow, TESForm* apSlotToReplace)
{
    ENGINE_FUNCTION(s_unequipFunc, 38901);

    const ScopedEquipOverride equipOverride;

    spdlog::debug("Call Actor[{:X}]::UnEquip(), item id: {:X}, extra data? {}, count: {}", apActor->formID, apItem->formID, apExtraDataList != nullptr, aCount);

    return s_unequipFunc(this, apActor, apItem, apExtraDataList, aCount, apSlot, abQueueEquip, abForceEquip, abPlaySound, abApplyNow, apSlotToReplace);
}

void* EquipManager::EquipSpell(Actor* apActor, TESForm* apSpell, uint32_t aSlotId)
{
    ENGINE_FUNCTION(s_equipFunc, 38896);

    const ScopedEquipOverride equipOverride;

    return s_equipFunc(this, apActor, apSpell, aSlotId);
}

void* EquipManager::UnEquipSpell(Actor* apActor, TESForm* apSpell, uint32_t aSlotId)
{
    ENGINE_FUNCTION(s_unequipFunc, 38903);

    const ScopedEquipOverride equipOverride;

    return s_unequipFunc(this, apActor, apSpell, aSlotId);
}

void* EquipManager::EquipShout(Actor* apActor, TESForm* apShout)
{
    ENGINE_FUNCTION(s_equipFunc, 38897);

    const ScopedEquipOverride equipOverride;

    return s_equipFunc(this, apActor, apShout);
}

void* EquipManager::UnEquipShout(Actor* apActor, TESForm* apShout)
{
    // ActorEquipManager::UnequipShout, the mirror of EquipShout (38897). Not 38903: that is the unequip
    // by slot (left, right, voice) and takes the slot as a fourth argument.
    ENGINE_FUNCTION(s_unequipFunc, 38904);

    const ScopedEquipOverride equipOverride;

    return s_unequipFunc(this, apActor, apShout);
}

void EquipManager::UnequipAll(Actor* apActor)
{
    ENGINE_FUNCTION(s_unequipAll, 38899);

    if (!apActor)
        return;
    const ScopedEquipOverride equipOverride;
    s_unequipAll(this, apActor); // through UnequipAllHook
}

using WornStack = WornStacks::Stack<TESForm, ExtraDataList>;

namespace
{
// The actor's worn stacks now, as UnequipAllVisitor reads them (count: an ammo entry's delta, else 1).
std::vector<WornStack> WornStacksOf(const Actor* apActor) noexcept
{
    std::vector<WornStack> worn;
    const auto* pChanges = apActor->GetContainerChanges();
    if (!pChanges || !pChanges->entries)
        return worn;
    for (const auto* pEntry : *pChanges->entries)
    {
        if (!pEntry || !pEntry->form || !pEntry->dataList)
            continue;
        const int32_t cCount = pEntry->form->formType == FormType::Ammo ? pEntry->count : 1;
        for (auto* pList : *pEntry->dataList)
        {
            if (!pList)
                continue;
            if (pList->Contains(ExtraDataType::Worn))
                worn.push_back({pEntry->form, pList, false, cCount});
            if (pList->Contains(ExtraDataType::WornLeft))
                worn.push_back({pEntry->form, pList, true, cCount});
        }
    }
    return worn;
}

// ActorEquipManager::UnequipAll 38899 from every caller (ours, the console's 22352, Papyrus Actor.UnequipAll): not
// through its walk (16096), whose unequip can free the node it holds next (WornStacks.h).
struct UnequipAll : Hooks::Detour<38899>
{
    static void Hook(EquipManager* apThis, Actor* apActor)
    {
        ENGINE_FUNCTION(s_unequipObject, 38901);
        ENGINE_FUNCTION(s_leftHandSlot, 23607);
        ENGINE_FUNCTION(s_rightHandSlot, 23608);

        if (!apActor)
            return Real(apThis, apActor);
        // Each unequip as UnequipAllVisitor (38942) makes it: the caller's overrides, if any, stay in force.
        const bool cAll = WornStacks::UnequipAllThenEngine([apActor] { return WornStacksOf(apActor); },
                                                           [apThis, apActor](const WornStack& acStack)
                                                           {
                                                               TESForm* pSlot = acStack.Left ? s_leftHandSlot() : s_rightHandSlot();
                                                               s_unequipObject(apThis, apActor, acStack.pItem, acStack.pList, acStack.Count, pSlot, false, false, true, false, nullptr);
                                                           },
                                                           [apThis, apActor] { Real(apThis, apActor); });
        if (cAll || !apActor->currentProcess)
            return;
        // A stack stayed worn, so 38899 is skipped: its hands' spells come off here, as it would (UnequipSpellInSlot).
        spdlog::warn("UnequipAll {:X}: worn stacks stayed", apActor->formID);
        for (uint32_t hand = 0; hand < 2; ++hand)
            if (TESForm* pHeld = apActor->currentProcess->equippedObject[hand]; pHeld && pHeld->formType == FormType::Spell)
                apThis->UnEquipSpell(apActor, pHeld, hand);
    }
};

// The owner's change, for the other games.
void PostItemChange(OwnedRef aOwned, const TESForm* apItem, const EquipData& acData, bool aUnequip)
{
    EquipmentChangeEvent evt{};
    evt.ActorId = aOwned->formID;
    evt.Count = static_cast<uint32_t>(acData.count);
    evt.ItemId = apItem->formID;
    evt.EquipSlotId = acData.pSlot ? acData.pSlot->formID : 0;
    evt.Unequip = aUnequip;
    evt.IsAmmo = apItem->formType == FormType::Ammo;

    World::Post(evt);
}

void PostSpellChange(OwnedRef aOwned, const TESForm* apSpell, const MagicEquipData& acData, bool aUnequip)
{
    EquipmentChangeEvent evt{};
    evt.ActorId = aOwned->formID;
    evt.ItemId = apSpell->formID;
    evt.EquipSlotId = acData.pEquipSlot->formID;
    evt.Unequip = aUnequip;
    evt.IsSpell = true;

    World::Post(evt);
}

void PostShoutChange(OwnedRef aOwned, const TESForm* apShout, bool aUnequip)
{
    EquipmentChangeEvent evt{};
    evt.ActorId = aOwned->formID;
    evt.ItemId = apShout->formID;
    evt.Unequip = aUnequip;
    evt.IsShout = true;

    World::Post(evt);
}

// No actor: refused, as the engine's workers read it unchecked (38929 reads +0xCC).
template <uint32_t Id, class Data> struct NoActor : Hooks::Before<Id>
{
    static bool Hook(EquipManager*, Actor* apActor, TESForm*, Data*) { return !apActor; }
};

// Each change of this game's actor is sent for its copies, but none queued. Not a consumable (a copy's game would use
// it up twice).
struct Equip : Hooks::OnOwned<38929>
{
    static void* Hook(EquipManager* apThis, OwnedRef aOwned, TESForm* apItem, EquipData* apData)
    {
        if (!apItem->IsConsumable() && !apData->bQueueEquip)
            PostItemChange(aOwned, apItem, *apData, false);
        const ScopedUnequipOverride _;
        return Real(apThis, aOwned.Get(), apItem, apData);
    }
};

// Not one inside our equip (that equip is sent).
struct UnEquip : Hooks::OnOwned<38934>
{
    static void* Hook(EquipManager* apThis, OwnedRef aOwned, TESForm* apItem, EquipData* apData)
    {
        if (!ScopedUnequipOverride::IsOverriden() && !apData->bQueueEquip)
            PostItemChange(aOwned, apItem, *apData, true);
        spdlog::debug("UnEquipHook, actor: {:X}", aOwned->formID);
        const ItemMenuWatch::Change cChange(aOwned.Get()); // its unequip can merge and free a worn list (16067)
        return Real(apThis, aOwned.Get(), apItem, apData);
    }
};

struct EquipSpell : Hooks::OnOwned<38928>
{
    static void* Hook(EquipManager* apThis, OwnedRef aOwned, TESForm* apSpell, MagicEquipData* apData)
    {
        if (!apData->bQueueEquip)
            PostSpellChange(aOwned, apSpell, *apData, false);
        const ScopedUnequipOverride _;
        return Real(apThis, aOwned.Get(), apSpell, apData);
    }
};

struct UnEquipSpell : Hooks::OnOwned<38933>
{
    static void* Hook(EquipManager* apThis, OwnedRef aOwned, TESForm* apSpell, MagicEquipData* apData)
    {
        if (!ScopedUnequipOverride::IsOverriden() && !apData->bQueueEquip)
            PostSpellChange(aOwned, apSpell, *apData, true);
        return Real(apThis, aOwned.Get(), apSpell, apData);
    }
};

// Every shout, as ShoutEquipData's queue flag is not known.
struct EquipShout : Hooks::OnOwned<38930>
{
    static void* Hook(EquipManager* apThis, OwnedRef aOwned, TESForm* apShout, ShoutEquipData* apData)
    {
        PostShoutChange(aOwned, apShout, false);
        const ScopedUnequipOverride _;
        return Real(apThis, aOwned.Get(), apShout, apData);
    }
};

struct UnEquipShout : Hooks::OnOwned<38935>
{
    static void* Hook(EquipManager* apThis, OwnedRef aOwned, TESForm* apShout, ShoutEquipData* apData)
    {
        if (!ScopedUnequipOverride::IsOverriden())
            PostShoutChange(aOwned, apShout, true);
        return Real(apThis, aOwned.Get(), apShout, apData);
    }
};

Hooks::Initializer s_equipmentHooks(
    []
    {
        const HookGate cGate(__FILE__);

        Hooks::Install<NoActor<38929, EquipData>>();
        Hooks::Install<NoActor<38934, EquipData>>();
        Hooks::Install<NoActor<38928, MagicEquipData>>();
        Hooks::Install<NoActor<38933, MagicEquipData>>();
        Hooks::Install<NoActor<38930, ShoutEquipData>>();
        Hooks::Install<NoActor<38935, ShoutEquipData>>();
        Hooks::Install<Equip>();
        Hooks::Install<UnEquip>();
        Hooks::Install<EquipSpell>();
        Hooks::Install<UnEquipSpell>();
        Hooks::Install<EquipShout>();
        Hooks::Install<UnEquipShout>();
        Hooks::Install<UnequipAll>(); // ActorEquipManager::UnequipAll(this, actor)
    });
} // namespace
