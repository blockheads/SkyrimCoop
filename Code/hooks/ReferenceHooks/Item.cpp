// TESObjectREFR's item hooks: a container's items added, removed, improved.
#include <FreedWornList.h>
#include <atomic>
#include <References.h>
#include <items/Overrides.h>
#include <items/ItemChanges.h>

#include <core/World.h>
#include <Papyrus/GuestScripts.h>
#include <items/InventoryChangeEvent.h>
#include <items/LooseItemEvents.h>

#include <ExtraData/ExtraContainerChanges.h>
#include <items/ContainerTransfers.h>
#include <Interface/ItemMenuWatch.h>
#include <Interface/UI.h>
#include <ExtraData/ExtraDataList.h>
#include <Forms/EnchantmentItem.h>
#include <core/ItemIds.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/Core.h>
#include <Functions/References.h>
#include <ItemCalls.h>
#include <PlayerCharacter.h>

namespace
{
struct AddInventoryItem : Hooks::Detour<19708>
{
    static void Hook(TESObjectREFR* apThis, TESBoundObject* apItem, ExtraDataList* apExtraData, int32_t aCount, TESObjectREFR* apOldOwner)
    {
        if (!ScopedInventoryOverride::IsOverriden())
        {
            Inventory::Entry item{};
            item.BaseId = ItemId(apItem->formID).value_or(GameId{});
            item.Count = aCount;

            if (apExtraData)
                ItemCalls::GetItemFromExtraData(item, apExtraData);

            InventoryChangeEvent event(apThis->formID, std::move(item));
            event.StoryGiven = GuestScripts::StoryGiving() && !(apExtraData && ItemCalls::HeldOnlyByDropQuest(*apExtraData));
            event.AliasHeld = apExtraData && ItemCalls::HeldForParty(*apExtraData);
            World::Post(std::move(event));
        }

        spdlog::debug("Adding inventory item {:X} to {:X}", apItem->formID, apThis->formID);

        Real(apThis, apItem, apExtraData, aCount, apOldOwner);
    }
};

// An item leaving aRef's inventory, as InventoryService sends it.
void SendRemoval(const TESObjectREFR* apRef, const TESBoundObject* apItem, int32_t aCount, ExtraDataList* apExtraList, const TESObjectREFR* apTarget) noexcept
{
    Inventory::Entry item{};
    item.BaseId = ItemId(apItem->formID).value_or(GameId{});
    if (apExtraList)
    {
        const ScopedExtraDataOverride _;
        ItemCalls::GetItemFromExtraData(item, apExtraList);
    }
    item.Count = -aCount;
    InventoryChangeEvent event(apRef->formID, std::move(item));
    event.MovedWith = apTarget ? apTarget->formID : 0;
    World::Post(std::move(event));
}

// The holder's stacks of the item before and after aCall, the difference raised as item changes (ItemChanges::Diff).
template <class TCall> auto SendsTaken(TESObjectREFR* apOwner, TESBoundObject* apItem, const TESObjectREFR* apTarget, TCall&& aCall)
{
    // 19689 returns early with no changes (16039): read nothing that would make them (16040).
    if (!apOwner->FindContainerChanges())
        return std::forward<TCall>(aCall)();
    const auto cStacks = [&] { return ItemCalls::GetInventory(*apOwner, [apItem](TESForm& aForm) { return &aForm == apItem; }).Entries; };
    const auto cBefore = cStacks();
    auto result = std::forward<TCall>(aCall)();
    for (auto& change : ItemChanges::Diff(cBefore, cStacks()))
    {
        InventoryChangeEvent event(apOwner->formID, std::move(change));
        event.MovedWith = apTarget && event.Item.Count < 0 ? apTarget->formID : 0;
        World::Post(std::move(event));
    }
    return result;
}

std::atomic<bool> s_movesContainerItems{true};

bool ProposeContainerTransfer(const TESObjectREFR* apSource, const TESObjectREFR* apTarget, const TESBoundObject* apItem,
                              int32_t aCount, ExtraDataList* apExtra, ITEM_REMOVE_REASON aReason)
{
    const auto* pUI = UI::Get();
    if (s_movesContainerItems.load(std::memory_order_relaxed) || ScopedInventoryOverride::IsOverriden() || !apSource ||
        !apTarget || !apItem || !pUI || !pUI->GetMenuOpen("ContainerMenu"))
        return false;
    Inventory::Entry item;
    item.BaseId = ItemId(apItem->formID).value_or(GameId{});
    if (apExtra)
        ItemCalls::GetItemFromExtraData(item, apExtra);
    item.Count = aCount;
    return ContainerTransfers::Propose(World::Get(), apSource->formID, apTarget->formID, std::move(item),
                                      aReason == ITEM_REMOVE_REASON::kSteal);
}

struct RemoveInventoryItem : Hooks::Detour<19689>
{
    static BSPointerHandle<TESObjectREFR>* Hook(TESObjectREFR* apThis, BSPointerHandle<TESObjectREFR>* apResult, TESBoundObject* apItem, int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apExtraList, TESObjectREFR* apMoveToRef, const NiPoint3* apDropLoc, const NiPoint3* apRotate)
    {
        if (ProposeContainerTransfer(apThis, apMoveToRef, apItem, aCount, apExtraList, aReason))
        {
            *apResult = {};
            return apResult;
        }
        const bool cPlayerDrop = aReason == ITEM_REMOVE_REASON::kDropping && apItem && apThis == PlayerCharacter::Get() &&
                                 !ScopedInventoryOverride::IsOverriden();
        // No list: 16059 takes loose ones, then stacks with extra data (a "[Q]" one): what it took is read after.
        if (!ScopedInventoryOverride::IsOverriden() && !cPlayerDrop && apItem && !apExtraList)
        {
            const ScopedItemRemovalOverride _;
            return SendsTaken(apThis, apItem, apMoveToRef,
                              [&] { return Real(apThis, apResult, apItem, aCount, aReason, apExtraList, apMoveToRef, apDropLoc, apRotate); });
        }
        if (!ScopedInventoryOverride::IsOverriden() && !cPlayerDrop)
            SendRemoval(apThis, apItem, aCount, apExtraList, apMoveToRef);

        spdlog::debug("Removing inventory item {:X} from {:X}", apItem->formID, apThis->formID);

        if (cPlayerDrop)
        {
            Inventory::Entry item{};
            item.BaseId = ItemId(apItem->formID).value_or(GameId{});
            if (apExtraList)
                ItemCalls::GetItemFromExtraData(item, apExtraList);
            item.Count = -aCount;
            World::Post(InventoryChangeEvent(apThis->formID, std::move(item), true));

            const ScopedInventoryOverride _;
            const ScopedItemRemovalOverride cRemoving;
            BSPointerHandle<TESObjectREFR>* pResult =
                Real(apThis, apResult, apItem, aCount, aReason, apExtraList, apMoveToRef, apDropLoc, apRotate);
            if (const TESObjectREFR* pDropped = pResult ? TESObjectREFR::GetByHandle(pResult->handle.iBits) : nullptr)
                World::Post(ItemDroppedEvent{pDropped->formID});
            return pResult;
        }
        const ScopedItemRemovalOverride _;

        return Real(apThis, apResult, apItem, aCount, aReason, apExtraList, apMoveToRef, apDropLoc, apRotate);
    }
};

thread_local FreedWornList s_freedWornList;

// RemoveItem's unequip of a worn stack for an owner with no process (19694): it may free the stack's list (16067)
// and always answers 1. The freed list is remembered for the RemoveItem that follows.
struct UnequipForRemove : Hooks::Detour<19694>
{
    static bool Hook(TESObjectREFR* apThis, TESBoundObject* apItem, uint32_t aCount, ExtraDataList* apList)
    {
        const bool cResult = Real(apThis, apItem, aCount, apList);
        std::vector<const void*> held;
        if (const auto* pChanges = apThis ? apThis->GetContainerChanges() : nullptr; pChanges && pChanges->entries)
            for (const auto* pEntry : *pChanges->entries)
                if (pEntry && pEntry->form == apItem && pEntry->dataList)
                    for (ExtraDataList* pList : *pEntry->dataList)
                        held.push_back(pList);
        s_freedWornList.Unequipped(apList, held);
        return cResult;
    }
};

// A removal the engine makes on the inventory itself, not through TESObjectREFR::RemoveItem (the Training Menu's and a
// fine's gold, PayGoldToContainer 37511; a trapped soul's gem): sent as that one is.
// InventoryChanges::RemoveItem (16059, CommonLibSSE-NG): apRef is the inventory's owner, apDropLoc a reference.
struct RemoveFromInventory : Hooks::Detour<16059>
{
    static BSPointerHandle<TESObjectREFR>* Hook(ExtraContainerChanges::Data* apThis, BSPointerHandle<TESObjectREFR>* apResult, TESObjectREFR* apRef, TESBoundObject* apItem,
                                                        int32_t aCount, ITEM_REMOVE_REASON aReason, ExtraDataList* apExtraList, TESObjectREFR* apMoveToRef, const NiPoint3* apDropLoc,
                                                        TESObjectREFR* apDropRef)
    {
        struct Depth
        {
            Depth() noexcept { s_freedWornList.Enter(); }
            ~Depth() { s_freedWornList.Leave(); }
            NO_COPY_MOVE(Depth);
        };
        const Depth depth;
        // The list 19694's unequip just freed: taken from no stack, not freed again.
        if (s_freedWornList.IsFreed(apExtraList))
            apExtraList = nullptr;
        TESObjectREFR* pOwner = apRef ? apRef : apThis ? apThis->parent : nullptr;
        if (!ScopedItemRemovalOverride::IsOverriden() &&
            ProposeContainerTransfer(pOwner, apMoveToRef, apItem, aCount, apExtraList, aReason))
        {
            *apResult = {};
            return apResult;
        }
        if (pOwner && apItem && aCount > 0 && !ScopedInventoryOverride::IsOverriden() && !ScopedItemRemovalOverride::IsOverriden())
            SendRemoval(pOwner, apItem, aCount, apExtraList, apMoveToRef);
        const ItemMenuWatch::Change cChange(pOwner); // it may free a list an open item menu lists
        return Real(apThis, apResult, apRef, apItem, aCount, aReason, apExtraList, apMoveToRef, apDropLoc, apDropRef);
    }
};

// TESObjectREFR::PickLeveledBase (20232, our name): at its cell's load, a reference placed with ExtraLeveledItemBase rolls
// the list, takes the pick as its base (19785) and records it (0x80).
std::atomic<bool> s_picksLeveledBases{true};

struct PickLeveledBase : Hooks::Detour<20232>
{
    static void* Hook(TESObjectREFR* apThis)
    {
        if (!s_picksLeveledBases.load(std::memory_order_relaxed))
            return nullptr;
        return Real(apThis);
    }
};

// Tempering (InventoryChanges 16145) and enchanting (EnchantObject 16146) change one of a carried stack in place, past
// our add/remove hooks: the owner's stacks of the item before and after, the difference raised as item changes
// (ItemChanges::Diff; party-items.md, re/systems/inventory-changes.md).
template <class TCall> auto ImprovesStack(ExtraContainerChanges::Data* apChanges, TESBoundObject* apObject, TCall&& aCall)
{
    TESObjectREFR* pOwner = apChanges && apObject ? apChanges->parent : nullptr;
    const auto cStacks = [&] { return ItemCalls::GetInventory(*pOwner, [apObject](TESForm& aForm) { return &aForm == apObject; }).Entries; };
    const auto cBefore = pOwner ? cStacks() : std::vector<Inventory::Entry>{};
    auto result = std::forward<TCall>(aCall)();
    if (pOwner && !ScopedInventoryOverride::IsOverriden())
        for (auto& change : ItemChanges::Diff(cBefore, cStacks()))
            World::Post(InventoryChangeEvent(pOwner->formID, std::move(change)));
    return result;
}

struct Temper : Hooks::Detour<16145>
{
    static void* Hook(ExtraContainerChanges::Data* apChanges, TESBoundObject* apObject, ExtraDataList* apExtra, float aHealth)
    {
        return ImprovesStack(apChanges, apObject, [&] { return Real(apChanges, apObject, apExtra, aHealth); });
    }
};

struct EnchantObject : Hooks::Detour<16146>
{
    static ExtraDataList* Hook(ExtraContainerChanges::Data* apChanges, TESBoundObject* apObject, ExtraDataList* apExtra,
                                        EnchantmentItem* apEnchantment, uint16_t aCharge)
    {
        return ImprovesStack(apChanges, apObject, [&] { return Real(apChanges, apObject, apExtra, apEnchantment, aCharge); });
    }
};

Hooks::Initializer s_objectReferenceItemHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<AddInventoryItem>();
        Hooks::Install<Temper>();
        Hooks::Install<EnchantObject>();
        Hooks::Install<RemoveInventoryItem>();
        Hooks::Install<RemoveFromInventory>();
        Hooks::Install<UnequipForRemove>();
        Hooks::Install<PickLeveledBase>();
    });
} // namespace

void ItemCalls::SetPicksLeveledBases(bool aPicks) noexcept
{
    s_picksLeveledBases.store(aPicks, std::memory_order_relaxed);
}

void ItemCalls::SetMovesContainerItems(bool aMoves) noexcept
{
    s_movesContainerItems.store(aMoves, std::memory_order_relaxed);
}
