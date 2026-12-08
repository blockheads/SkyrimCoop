#include <Interface/ItemMenuWatch.h>
#include <EquipManager.h>
#include <ActorTokens.h>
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


namespace
{
Hooks::TrampolineOf<38934> RealUnEquip;
Hooks::TrampolineOf<38929> RealEquip;
Hooks::TrampolineOf<38928> RealEquipSpell;
Hooks::TrampolineOf<38933> RealUnEquipSpell;
Hooks::TrampolineOf<38930> RealEquipShout;
Hooks::TrampolineOf<38935> RealUnEquipShout;
} // namespace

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
} // namespace
namespace
{
Hooks::TrampolineOf<38899> RealUnequipAll;
} // namespace

void EquipManager::UnequipAll(Actor* apActor)
{
    ENGINE_FUNCTION(s_unequipAll, 38899);

    if (!apActor)
        return;
    const ScopedEquipOverride equipOverride;
    s_unequipAll(this, apActor); // through UnequipAllHook
}

namespace
{
// ActorEquipManager::UnequipAll 38899 from every caller (ours, the console's 22352, Papyrus Actor.UnequipAll): not
// through its walk (16096), whose unequip can free the node it holds next (WornStacks.h).
void UnequipAllHook(EquipManager* apThis, Actor* apActor)
{
    ENGINE_FUNCTION(s_unequipObject, 38901);
    ENGINE_FUNCTION(s_leftHandSlot, 23607);
    ENGINE_FUNCTION(s_rightHandSlot, 23608);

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

// A copy holds the spells and shouts its owner holds: only our calls pass (ScopedEquipOverride), its engine's would differ.
bool CopyTakesOurs(CopyRef) noexcept
{
    return ScopedEquipOverride::IsOverriden();
}

// Each pair answers whether Skyrim's own call runs, one overload per side.
struct Equip
{
    // A copy wears what its owner wears: only our calls pass (ScopedEquipOverride); its own engine's choices would differ.
    static bool On(CopyRef aCopy, const TESForm* apItem, const EquipData*) noexcept
    {
        const bool cOurs = ScopedEquipOverride::IsOverriden();
        spdlog::info("Copy {:X} equip {:X}: {}", aCopy->formID, apItem->formID, cOurs ? "ours" : "the engine's, refused");
        return cOurs;
    }
    // This game decides, so its change is sent; not a consumable (a copy's game would use it up twice) nor a queued one.
    static bool On(OwnedRef aOwned, const TESForm* apItem, const EquipData* apData) noexcept
    {
        if (!apItem->IsConsumable() && !apData->bQueueEquip)
            PostItemChange(aOwned, apItem, *apData, false);
        return true;
    }
};

struct UnEquip
{
    // A copy takes off what its owner does (ours), and an item that leaves it: refused, the game would retry forever.
    static bool On(CopyRef aCopy, const TESForm* apItem, const EquipData*) noexcept
    {
        const bool cRemoved = ScopedInventoryOverride::IsOverriden() || ScopedItemRemovalOverride::IsOverriden();
        spdlog::info("Copy {:X} unequip {:X}: {}", aCopy->formID, apItem->formID,
                     ScopedEquipOverride::IsOverriden() ? "ours" : cRemoved ? "ours (item removed)" : "the engine's, refused");
        return ScopedEquipOverride::IsOverriden() || cRemoved;
    }
    // This game decides, so its change is sent; not one inside our equip (that equip is sent) nor a queued one.
    static bool On(OwnedRef aOwned, const TESForm* apItem, const EquipData* apData) noexcept
    {
        if (!ScopedUnequipOverride::IsOverriden() && !apData->bQueueEquip)
            PostItemChange(aOwned, apItem, *apData, true);
        return true;
    }
};

struct EquipSpell
{
    // A copy's hands follow its owner's (CopyTakesOurs).
    static bool On(CopyRef aCopy, const TESForm*, const MagicEquipData*) noexcept { return CopyTakesOurs(aCopy); }
    // This game decides, so its spell is sent for the copies; not a queued one.
    static bool On(OwnedRef aOwned, const TESForm* apSpell, const MagicEquipData* apData) noexcept
    {
        if (!apData->bQueueEquip)
            PostSpellChange(aOwned, apSpell, *apData, false);
        return true;
    }
};

struct UnEquipSpell
{
    // A copy's hands follow its owner's (CopyTakesOurs).
    static bool On(CopyRef aCopy, const TESForm*, const MagicEquipData*) noexcept { return CopyTakesOurs(aCopy); }
    // This game decides, so its change is sent; not one inside our equip (that equip is sent) nor a queued one.
    static bool On(OwnedRef aOwned, const TESForm* apSpell, const MagicEquipData* apData) noexcept
    {
        if (!ScopedUnequipOverride::IsOverriden() && !apData->bQueueEquip)
            PostSpellChange(aOwned, apSpell, *apData, true);
        return true;
    }
};

struct EquipShout
{
    // A copy's hands follow its owner's (CopyTakesOurs).
    static bool On(CopyRef aCopy, const TESForm*) noexcept { return CopyTakesOurs(aCopy); }
    // This game decides, so its shout is sent; all of them, as ShoutEquipData's queue flag is not known.
    static bool On(OwnedRef aOwned, const TESForm* apShout) noexcept
    {
        PostShoutChange(aOwned, apShout, false);
        return true;
    }
};

struct UnEquipShout
{
    // A copy's hands follow its owner's (CopyTakesOurs).
    static bool On(CopyRef aCopy, const TESForm*) noexcept { return CopyTakesOurs(aCopy); }
    // This game decides, so its change is sent; not one inside our equip (that equip is sent).
    static bool On(OwnedRef aOwned, const TESForm* apShout) noexcept
    {
        if (!ScopedUnequipOverride::IsOverriden())
            PostShoutChange(aOwned, apShout, true);
        return true;
    }
};

void* EquipHook(EquipManager* apThis, Actor* apActor, TESForm* apItem, EquipData* apData)
{
    if (!apActor || !apActor->Ask<Equip>(apItem, apData))
        return nullptr;

    const ScopedUnequipOverride _;

    return RealEquip(apThis, apActor, apItem, apData);
}

void* UnEquipHook(EquipManager* apThis, Actor* apActor, TESForm* apItem, EquipData* apData)
{
    if (!apActor || !apActor->Ask<UnEquip>(apItem, apData))
        return nullptr;

    spdlog::debug("UnEquipHook, actor: {:X}", apActor->formID);
    const ItemMenuWatch::Change cChange(apActor); // its unequip can merge and free a worn list (16067)
    return RealUnEquip(apThis, apActor, apItem, apData);
}

void* EquipSpellHook(EquipManager* apThis, Actor* apActor, TESForm* apSpell, MagicEquipData* apData)
{
    if (!apActor || !apActor->Ask<EquipSpell>(apSpell, apData))
        return nullptr;

    const ScopedUnequipOverride _;

    return RealEquipSpell(apThis, apActor, apSpell, apData);
}

void* UnEquipSpellHook(EquipManager* apThis, Actor* apActor, TESForm* apSpell, MagicEquipData* apData)
{
    if (!apActor || !apActor->Ask<UnEquipSpell>(apSpell, apData))
        return nullptr;

    return RealUnEquipSpell(apThis, apActor, apSpell, apData);
}

void* EquipShoutHook(EquipManager* apThis, Actor* apActor, TESForm* apShout, ShoutEquipData* apData)
{
    if (!apActor || !apActor->Ask<EquipShout>(apShout))
        return nullptr;

    const ScopedUnequipOverride _;

    return RealEquipShout(apThis, apActor, apShout, apData);
}

void* UnEquipShoutHook(EquipManager* apThis, Actor* apActor, TESForm* apShout, ShoutEquipData* apData)
{
    if (!apActor || !apActor->Ask<UnEquipShout>(apShout))
        return nullptr;

    return RealUnEquipShout(apThis, apActor, apShout, apData);
}

Hooks::Initializer s_equipmentHooks(
    []
    {
        const HookGate cGate(__FILE__);

        HOOK_ID(38929, RealEquip, EquipHook);
        HOOK_ID(38934, RealUnEquip, UnEquipHook);
        HOOK_ID(38928, RealEquipSpell, EquipSpellHook);
        HOOK_ID(38933, RealUnEquipSpell, UnEquipSpellHook);
        HOOK_ID(38930, RealEquipShout, EquipShoutHook);
        HOOK_ID(38935, RealUnEquipShout, UnEquipShoutHook);
        HOOK_ID(38899, RealUnequipAll, UnequipAllHook); // ActorEquipManager::UnequipAll(this, actor)
    });
} // namespace
