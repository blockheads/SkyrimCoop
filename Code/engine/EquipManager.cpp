#include <Interface/ItemMenuWatch.h>
#include <HookSwitch.h>

#include <EquipManager.h>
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
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>

struct BGSEquipSlot : TESForm
{
};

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

using TEquip = void*(EquipManager*, Actor* apActor, TESForm* apItem, EquipData* apData);
using TUnEquip = void*(EquipManager*, Actor* apActor, TESForm* apItem, EquipData* apData);
using TEquipSpell = void*(EquipManager*, Actor* apActor, TESForm* apSpell, MagicEquipData* apData);
using TUnEquipSpell = void*(EquipManager*, Actor* apActor, TESForm* apSpell, MagicEquipData* apData);
using TEquipShout = void*(EquipManager*, Actor* apActor, TESForm* apShout, ShoutEquipData* apData);
using TUnEquipShout = void*(EquipManager*, Actor* apActor, TESForm* apShout, ShoutEquipData* apData);

TUnEquip* RealUnEquip = nullptr;
TEquip* RealEquip = nullptr;
TEquipSpell* RealEquipSpell = nullptr;
TUnEquipSpell* RealUnEquipSpell = nullptr;
TEquipShout* RealEquipShout = nullptr;
TUnEquipShout* RealUnEquipShout = nullptr;

EquipManager* EquipManager::Get() noexcept
{
    POINTER_SKYRIMSE(EquipManager*, s_singleton, 400636);

    return *s_singleton.Get();
}

void* EquipManager::Equip(Actor* apActor, TESForm* apItem, ExtraDataList* apExtraDataList, int aCount, TESForm* apSlot, bool abQueueEquip, bool abForceEquip, bool abPlaySound, bool abApplyNow)
{
    using TEquipInternal = void*(EquipManager*, Actor* apActor, TESForm* apItem, ExtraDataList* apExtraDataList, int aCount, TESForm* apSlot, bool abQueueEquip, bool abForceEquip, bool abPlaySound, bool abApplyNow);
    POINTER_SKYRIMSE(TEquipInternal, s_equipFunc, 38894);

    ScopedEquipOverride equipOverride;

    spdlog::debug("Call Actor[{:X}]::Equip(), item id: {:X}, extra data? {}, count: {}", apActor->formID, apItem->formID, (bool)apExtraDataList, aCount);

    return s_equipFunc(this, apActor, apItem, apExtraDataList, aCount, apSlot, abQueueEquip, abForceEquip, abPlaySound, abApplyNow);
}

void* EquipManager::UnEquip(Actor* apActor, TESForm* apItem, ExtraDataList* apExtraDataList, int aCount, TESForm* apSlot, bool abQueueEquip, bool abForceEquip, bool abPlaySound, bool abApplyNow, TESForm* apSlotToReplace)
{
    using TUnEquipInternal = void*(EquipManager*, Actor* apActor, TESForm* apItem, ExtraDataList* apExtraDataList, int aCount, TESForm* apSlot, bool abQueueEquip, bool abForceEquip, bool abPlaySound, bool abApplyNow, TESForm* apSlotToReplace);
    POINTER_SKYRIMSE(TUnEquipInternal, s_unequipFunc, 38901);

    ScopedEquipOverride equipOverride;

    spdlog::debug("Call Actor[{:X}]::UnEquip(), item id: {:X}, extra data? {}, count: {}", apActor->formID, apItem->formID, (bool)apExtraDataList, aCount);

    return s_unequipFunc(this, apActor, apItem, apExtraDataList, aCount, apSlot, abQueueEquip, abForceEquip, abPlaySound, abApplyNow, apSlotToReplace);
}

void* EquipManager::EquipSpell(Actor* apActor, TESForm* apSpell, uint32_t aSlotId)
{
    using TEquipSpellInternal = void*(EquipManager*, Actor*, TESForm*, uint32_t);
    POINTER_SKYRIMSE(TEquipSpellInternal, s_equipFunc, 38896);

    ScopedEquipOverride equipOverride;

    return s_equipFunc(this, apActor, apSpell, aSlotId);
}

void* EquipManager::UnEquipSpell(Actor* apActor, TESForm* apSpell, uint32_t aSlotId)
{
    using TUnEquipSpellInternal = void*(EquipManager*, Actor*, TESForm*, uint32_t);
    POINTER_SKYRIMSE(TUnEquipSpellInternal, s_unequipFunc, 38903);

    ScopedEquipOverride equipOverride;

    return s_unequipFunc(this, apActor, apSpell, aSlotId);
}

void* EquipManager::EquipShout(Actor* apActor, TESForm* apShout)
{
    using TEquipShoutInternal = void*(EquipManager*, Actor*, TESForm*);
    POINTER_SKYRIMSE(TEquipShoutInternal, s_equipFunc, 38897);

    ScopedEquipOverride equipOverride;

    return s_equipFunc(this, apActor, apShout);
}

void* EquipManager::UnEquipShout(Actor* apActor, TESForm* apShout)
{
    // ActorEquipManager::UnequipShout, the mirror of EquipShout (38897). Not 38903: that is the unequip
    // by slot (left, right, voice) and takes the slot as a fourth argument.
    using TUnEquipShoutInternal = void*(EquipManager*, Actor*, TESForm*);
    POINTER_SKYRIMSE(TUnEquipShoutInternal, s_unequipFunc, 38904);

    ScopedEquipOverride equipOverride;

    return s_unequipFunc(this, apActor, apShout);
}

using WornStack = WornStacks::Stack<TESForm, ExtraDataList>;

// The actor's worn stacks now, as UnequipAllVisitor reads them (count: an ammo entry's delta, else 1).
static std::vector<WornStack> WornStacksOf(Actor* apActor) noexcept
{
    std::vector<WornStack> worn;
    auto* pChanges = apActor->GetContainerChanges();
    if (!pChanges || !pChanges->entries)
        return worn;
    for (auto* pEntry : *pChanges->entries)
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

using TUnEquipAll = void(EquipManager*, Actor*);
TUnEquipAll* RealUnequipAll = nullptr;

void EquipManager::UnequipAll(Actor* apActor)
{
    POINTER_SKYRIMSE(TUnEquipAll, s_unequipAll, 38899);

    if (!apActor)
        return;
    ScopedEquipOverride equipOverride;
    s_unequipAll(this, apActor); // through UnequipAllHook
}

// ActorEquipManager::UnequipAll 38899 from every caller (ours, the console's 22352, Papyrus Actor.UnequipAll): not
// through its walk (16096), whose unequip can free the node it holds next (WornStacks.h).
void UnequipAllHook(EquipManager* apThis, Actor* apActor)
{
    using TUnequipObject = void*(EquipManager*, Actor*, TESForm*, ExtraDataList*, int, TESForm*, bool, bool, bool, bool, TESForm*);
    POINTER_SKYRIMSE(TUnequipObject, s_unequipObject, 38901);
    using THandSlot = TESForm*();
    POINTER_SKYRIMSE(THandSlot, s_leftHandSlot, 23607);
    POINTER_SKYRIMSE(THandSlot, s_rightHandSlot, 23608);

    if (!apActor)
        return RealUnequipAll(apThis, apActor);
    // Each unequip as UnequipAllVisitor (38942) makes it: the caller's overrides, if any, stay in force.
    const bool cAll = WornStacks::UnequipAllThenEngine([apActor] { return WornStacksOf(apActor); },
                                                       [apThis, apActor](const WornStack& acStack)
                                                       {
                                                           TESForm* pSlot = acStack.Left ? s_leftHandSlot() : s_rightHandSlot();
                                                           s_unequipObject(apThis, apActor, acStack.pItem, acStack.pList, acStack.Count, pSlot, false, false, true, false, nullptr);
                                                       },
                                                       [apThis, apActor] { RealUnequipAll(apThis, apActor); });
    if (cAll || !apActor->currentProcess)
        return;
    // A stack stayed worn, so 38899 is skipped: its hands' spells come off here, as it would (UnequipSpellInSlot).
    spdlog::warn("UnequipAll {:X}: worn stacks stayed", apActor->formID);
    for (uint32_t hand = 0; hand < 2; ++hand)
        if (TESForm* pHeld = apActor->currentProcess->equippedObject[hand]; pHeld && pHeld->formType == FormType::Spell)
            apThis->UnEquipSpell(apActor, pHeld, hand);
}

void* EquipHook(EquipManager* apThis, Actor* apActor, TESForm* apItem, EquipData* apData)
{
    if (!apActor)
        return nullptr;

    const auto pExtension = apActor->GetExtension();
    if (pExtension->IsCopy())
    {
        // A copy takes only its owner's equipment (ours, under ScopedEquipOverride); the engine's own is refused.
        const bool cOurs = ScopedEquipOverride::IsOverriden();
        spdlog::info("Copy {:X} equip {:X}: {}", apActor->formID, apItem->formID, cOurs ? "ours" : "the engine's, refused");
        if (!cOurs)
            return nullptr;
    }

    // Consumables are "equipped" as well. We don't want this to sync, for several reasons.
    // The right hand item on the server would be overridden by the consumable.
    // Furthermore, the equip action on the other clients would doubly subtract the consumables.
    if (pExtension->IsLocal() && !apItem->IsConsumable() && !apData->bQueueEquip)
    {
        EquipmentChangeEvent evt{};
        evt.ActorId = apActor->formID;
        evt.Count = apData->count;
        evt.ItemId = apItem->formID;
        evt.EquipSlotId = apData->pSlot ? apData->pSlot->formID : 0;
        evt.IsAmmo = apItem->formType == FormType::Ammo;

        World::Runner().Trigger(evt);
    }

    ScopedUnequipOverride _;

    return RealEquip(apThis, apActor, apItem, apData);
}

void* UnEquipHook(EquipManager* apThis, Actor* apActor, TESForm* apItem, EquipData* apData)
{
    if (!apActor)
        return nullptr;

    const auto pExtension = apActor->GetExtension();
    if (pExtension->IsCopy())
    {
        // An item leaving the copy is unequipped: refused, the game would keep trying to unequip it.
        const bool cRemoved = ScopedInventoryOverride::IsOverriden() || ScopedItemRemovalOverride::IsOverriden();
        spdlog::info("Copy {:X} unequip {:X}: {}", apActor->formID, apItem->formID,
                     ScopedEquipOverride::IsOverriden() ? "ours" : cRemoved ? "ours (item removed)" : "the engine's, refused");
        if (!ScopedEquipOverride::IsOverriden() && !cRemoved)
            return nullptr;
    }

    if (pExtension->IsLocal() && !ScopedUnequipOverride::IsOverriden() && !apData->bQueueEquip)
    {
        EquipmentChangeEvent evt{};
        evt.ActorId = apActor->formID;
        evt.Count = apData->count;
        evt.ItemId = apItem->formID;
        evt.EquipSlotId = apData->pSlot ? apData->pSlot->formID : 0;
        evt.Unequip = true;
        evt.IsAmmo = apItem->formType == FormType::Ammo;

        World::Runner().Trigger(evt);
    }

    spdlog::debug("UnEquipHook, actor: {:X}", apActor->formID);
    const ItemMenuWatch::Change cChange(apActor); // its unequip can merge and free a worn list (16067)
    return RealUnEquip(apThis, apActor, apItem, apData);
}

void* EquipSpellHook(EquipManager* apThis, Actor* apActor, TESForm* apSpell, MagicEquipData* apData)
{
    if (!apActor)
        return nullptr;

    const auto pExtension = apActor->GetExtension();
    if (pExtension->IsCopy() && !ScopedEquipOverride::IsOverriden())
        return nullptr;

    if (pExtension->IsLocal() && !apData->bQueueEquip)
    {
        EquipmentChangeEvent evt{};
        evt.ActorId = apActor->formID;
        evt.ItemId = apSpell->formID;
        evt.EquipSlotId = apData->pEquipSlot->formID;
        evt.IsSpell = true;

        World::Runner().Trigger(evt);
    }

    ScopedUnequipOverride _;

    return RealEquipSpell(apThis, apActor, apSpell, apData);
}

void* UnEquipSpellHook(EquipManager* apThis, Actor* apActor, TESForm* apSpell, MagicEquipData* apData)
{
    if (!apActor)
        return nullptr;

    const auto pExtension = apActor->GetExtension();
    if (pExtension->IsCopy() && !ScopedEquipOverride::IsOverriden())
        return nullptr;

    if (pExtension->IsLocal() && !ScopedUnequipOverride::IsOverriden() && !apData->bQueueEquip)
    {
        EquipmentChangeEvent evt{};
        evt.ActorId = apActor->formID;
        evt.ItemId = apSpell->formID;
        evt.EquipSlotId = apData->pEquipSlot->formID;
        evt.Unequip = true;
        evt.IsSpell = true;

        World::Runner().Trigger(evt);
    }

    return RealUnEquipSpell(apThis, apActor, apSpell, apData);
}

void* EquipShoutHook(EquipManager* apThis, Actor* apActor, TESForm* apShout, ShoutEquipData* apData)
{
    if (!apActor)
        return nullptr;

    const auto pExtension = apActor->GetExtension();
    if (pExtension->IsCopy() && !ScopedEquipOverride::IsOverriden())
        return nullptr;

    // TODO: queue check?
    if (pExtension->IsLocal())
    {
        EquipmentChangeEvent evt{};
        evt.ActorId = apActor->formID;
        evt.ItemId = apShout->formID;
        evt.IsShout = true;

        World::Runner().Trigger(evt);
    }

    ScopedUnequipOverride _;

    return RealEquipShout(apThis, apActor, apShout, apData);
}

void* UnEquipShoutHook(EquipManager* apThis, Actor* apActor, TESForm* apShout, ShoutEquipData* apData)
{
    if (!apActor)
        return nullptr;

    const auto pExtension = apActor->GetExtension();
    if (pExtension->IsCopy() && !ScopedEquipOverride::IsOverriden())
        return nullptr;

    // TODO: queue check?
    if (pExtension->IsLocal() && !ScopedUnequipOverride::IsOverriden())
    {
        EquipmentChangeEvent evt{};
        evt.ActorId = apActor->formID;
        evt.ItemId = apShout->formID;
        evt.Unequip = true;
        evt.IsShout = true;

        World::Runner().Trigger(evt);
    }

    return RealUnEquipShout(apThis, apActor, apShout, apData);
}

static Hooks::Initializer s_equipmentHooks(
    []()
    {
        const HookGate cGate(__FILE__);

        HOOK_ID(38929, &RealEquip, EquipHook);
        HOOK_ID(38934, &RealUnEquip, UnEquipHook);
        HOOK_ID(38928, &RealEquipSpell, EquipSpellHook);
        HOOK_ID(38933, &RealUnEquipSpell, UnEquipSpellHook);
        HOOK_ID(38930, &RealEquipShout, EquipShoutHook);
        HOOK_ID(38935, &RealUnEquipShout, UnEquipShoutHook);
        HOOK_ID(38899, &RealUnequipAll, UnequipAllHook); // ActorEquipManager::UnequipAll(this, actor)
    });
