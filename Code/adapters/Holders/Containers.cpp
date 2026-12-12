#include <Components/TESContainer.h>
#include <ExtraData/ExtraCount.h>
#include <Forms/TESBoundObject.h>
#include <Forms/TESFaction.h>
#include <Interface/ItemMenuWatch.h>
#include <Interface/UI.h>
#include <RTTI.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Holders/Containers.h>
#include <adapters/Holders/MenuAccess.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/World/Loaded.h>

namespace Coop::Native
{
namespace
{
// Both the host queue and the harness status sample run between frames.
ProviderFailures s_failures;

struct PlayerMove
{
    uint32_t from{};
    uint32_t to{};
    uint32_t item{};
};
thread_local PlayerMove s_moving;

// Borrowed only between the last read and the immediate 16059 call.
struct Removal
{
    ExtraDataList* list{};
    int32_t count{};
};

bool HeldBase(const TESForm* apForm)
{
    // A carried torch is also a held item, even though a placed light is not a loose pickup.
    return ItemBase(apForm) || (apForm && !apForm->IsTemporary() && apForm->formType == FormType::Light);
}

int32_t Listed(const ExtraDataList& aList)
{
    const auto* extra = static_cast<const ExtraCount*>(aList.GetByType(ExtraCount::eExtraData));
    return extra ? std::max<int32_t>(0, extra->count) : 1;
}

void ReadLists(const ExtraContainerChanges::Entry& aEntry, HolderCounts& aCounts, HolderRead& aRead,
               const StackKey* apSelected, Removal& aRemoval)
{
    if (!aEntry.dataList)
        return;
    for (const auto* list : *aEntry.dataList)
        if (list && list->Contains(ExtraDataType::LeveledItem))
            aCounts.rolled = true;
    for (auto* list : *aEntry.dataList)
    {
        if (!list)
            continue;
        const int32_t count = std::min(Listed(*list), aCounts.Loose());
        aCounts.listed += count;
        if (!count)
            continue;
        const auto stack = Stack(*aEntry.form, list);
        if (!stack || stack->item.cannotWear)
            continue;
        if (stack->item.HasBinding())
        {
            if (stack->count == count)
            {
                aRead.bindings.push_back(*stack);
                if (apSelected && *apSelected == stack->item)
                    aRemoval = {list, count};
            }
            continue;
        }
        aRead.items[stack->item] += count;
        if (apSelected && *apSelected == stack->item && !aRemoval.count)
            aRemoval = {list, count};
    }
}

HolderRead Inspect(const TESObjectREFR& aRef, uint32_t aHandle, const StackKey* apSelected, Removal& aRemoval)
{
    HolderRead result{aHandle};
    if (aRef.formType == FormType::Character)
    {
        const auto& actor = static_cast<const Actor&>(aRef);
        result.process = actor.currentProcess != nullptr;
        const auto* faction = actor.currentVendorFaction;
        if (faction && faction->merchantContainer)
            result.vendorChest = faction->merchantContainer->formID;
    }
    // 11810 for a leveled NPC's placed base, 20194 for a container.
    if (const auto* owner = aRef.GetItemsOwner(); owner && !owner->IsTemporary())
        result.owner = ItemId{owner->formID};

    std::map<const TESForm*, HolderCounts> counts;
    if (const auto* base = aRef.GetContainer())
        for (uint32_t i = 0; i < base->count; ++i)
            if (const auto* entry = base->entries[i]; entry && HeldBase(entry->form))
                counts[entry->form].base += entry->count;
    if (const auto* changes = aRef.FindContainerChanges(); changes && changes->entries)
        for (const auto* entry : *changes->entries)
        {
            if (!entry || !HeldBase(entry->form))
                continue;
            auto& row = counts[entry->form];
            row.delta = entry->count;
            ReadLists(*entry, row, result, apSelected, aRemoval);
        }
    for (const auto& [form, row] : counts)
    {
        const auto loose = row.Loose();
        if (!loose)
            continue;
        const auto base = Stack(*form, nullptr);
        if (!base)
            continue;
        const auto& plain = base->item;
        result.items[plain] += loose;
        if (apSelected && plain == *apSelected && !aRemoval.count)
            aRemoval = {nullptr, loose};
    }
    return result;
}

int32_t Write(TESObjectREFR& aRef, TESBoundObject& aBase, const HolderEdit& aEdit, const Removal& aRemoval,
              PlayerCharacter* apPlayer)
{
    if (apPlayer && aEdit.player)
    {
        // 16059 supplies both references to 16149 and moves the source's real list.
        const bool store = aEdit.player->store;
        TESObjectREFR& player = *apPlayer;
        auto& from = store ? player : aRef;
        auto& to = store ? aRef : player;
        const auto count = std::min(store ? aEdit.delta : -aEdit.delta, aRemoval.count);
        if (count <= 0)
            return 0;
        const auto reason = static_cast<ITEM_REMOVE_REASON>(aEdit.player->reason);
        const ScopedSet moving(s_moving, PlayerMove{from.formID, to.formID, aBase.formID});
        from.RemoveItem(&aBase, count, reason, aRemoval.list, &to);
        return count;
    }
    if (aEdit.delta < 0)
    {
        const auto count = std::min(-aEdit.delta, aRemoval.count);
        if (count)
            aRef.RemoveItem(&aBase, count, ITEM_REMOVE_REASON::kRemove, aRemoval.list, nullptr);
        return count;
    }
    if (PlainStack(aEdit.item))
    {
        aRef.AddObjectToContainer(&aBase, nullptr, aEdit.delta, nullptr);
        return aEdit.delta;
    }
    // 16053 merges matching decorated stacks. ExtraCount is signed 16-bit.
    const auto count = std::min(aEdit.delta, INT16_MAX - aEdit.before);
    if (count <= 0)
        return 0;
    auto* list = MakeStackList(aEdit.item, count);
    if (!list)
        return 0;
    aRef.AddObjectToContainer(&aBase, list, count, nullptr);
    return count;
}

std::optional<HolderRead> Visit(TESObjectREFR* apRef, const HolderTarget& aTarget, const HolderEdit* apEdit,
                                bool aPrepare)
{
    if (!apRef || apRef == PlayerCharacter::Get() || apRef->formID != aTarget.form || apRef->IsDeleted() ||
        apRef->IsDisabled() || !apRef->baseForm || !apRef->GetContainer())
        return HolderRead{};
    if (aTarget.id.life == LifeId{})
    {
        if (apRef->formType != FormType::Reference || apRef->baseForm->formType != FormType::Container ||
            apRef->IsTemporary() != (aTarget.id.birth != ActionId{}) || (apRef->IsTemporary() && !aTarget.handle))
            return HolderRead{};
    }
    else if (apRef->formType != FormType::Character)
        return HolderRead{};

    const auto handle = apRef->GetHandle().handle.iBits;
    if (!handle || (aTarget.handle && handle != aTarget.handle))
        return HolderRead{};
    static_assert(static_cast<HolderReason>(ITEM_REMOVE_REASON::kSelling) == HolderReason::Sale);
    Removal removal;
    if (aPrepare && !apRef->FindContainerChanges())
    {
        // 16038 rolls untouched leveled entries. 16040 alone creates an empty changes list.
        const ItemMenuWatch::Change listed(apRef);
        if (ReadingMenu())
            return {};
        if (apRef->formType == FormType::Reference)
            apRef->InitInventoryIfRequired();
        if (ReadingMenu())
            return {};
        if (!apRef->GetContainerChanges())
            return HolderRead{};
        if (ReadingMenu())
            return {};
    }
    if (!apEdit)
        return Inspect(*apRef, handle, nullptr, removal);

    const auto& item = apEdit->item;
    if (!apEdit->delta || apEdit->delta == INT32_MIN || !item.WellFormed() || item.cannotWear ||
        (item.HasBinding() && (!apEdit->player || item.worn || item.wornLeft)))
        return HolderRead{};

    auto* player = apEdit->player ? PlayerCharacter::Get() : nullptr;
    if (apEdit->player && (!player || (aTarget.copy && !item.HasBinding())))
        return HolderRead{};
    if (player && !CanEditPlayerBag())
        return {};
    const auto* source = apEdit->player && apEdit->player->store ? player : (apEdit->delta < 0 ? apRef : nullptr);
    const StackBase resolved(item, source);
    auto* base = resolved.Get();
    if (!HeldBase(base))
        return HolderRead{};
    const ItemMenuWatch::Change listed(apRef);
    const ItemMenuWatch::Change carried(player);
    if (ReadingMenu())
        return {};
    // 19689 on an untouched container returns early without changes (16039). Create them first (16040).
    if (!apRef->GetContainerChanges())
        return HolderRead{};
    auto before = Inspect(*apRef, handle, &item, removal);
    if (ReadingMenu())
        return {};
    if (item.HasBinding())
    {
        // Recheck both physical lists while the two menus are unlinked. Never pass a loose selection.
        if (!player || !player->currentProcess || !player->GetContainerChanges())
            return before;
        Removal carriedList;
        const auto playerHandle = player->GetHandle().handle.iBits;
        const auto bag = Inspect(*player, playerHandle, &item, carriedList);
        const auto action = *apEdit->player;
        const auto count = action.store ? apEdit->delta : -apEdit->delta;
        const auto selected = action.store ? carriedList : removal;
        if (!selected.list || selected.count != count || !apEdit->recheck ||
            !apEdit->recheck({action, {item, count}}, before.bindings, bag.bindings))
            return before;
        if (ReadingMenu())
            return {};
        const auto attempted = Write(*apRef, *base, *apEdit, selected, player);
        Removal unused;
        auto after = Inspect(*apRef, handle, nullptr, unused);
        after.attempted = attempted;
        after.playerBindings = Inspect(*player, playerHandle, nullptr, unused).bindings;
        return after;
    }
    const auto row = before.items.find(item);
    if ((row == before.items.end() ? 0 : row->second) != apEdit->before ||
        ((item.worn || item.wornLeft) && (!before.process || apEdit->delta > 0)))
        return before;

    if (player && apEdit->player && apEdit->player->store)
    {
        // A put selects from the player's lists, even if the chest already has the same stack.
        removal = {};
        if (!player->GetContainerChanges())
            return before;
        Inspect(*player, player->GetHandle().handle.iBits, &item, removal);
        if (ReadingMenu())
            return {};
    }
    const auto attempted = Write(*apRef, *base, *apEdit, removal, player);
    // No row or list read above survives the write. The handle pins the reference through readback.
    Removal unused;
    auto after = Inspect(*apRef, handle, nullptr, unused);
    after.attempted = attempted;
    return after;
}
} // namespace

ProviderFailures ReadProviderFailures()
{
    return s_failures;
}

void Containers::Exhausted(ProviderWork aWork, SubjectId aProvider)
{
    const char* work = "stock return";
    if (aWork == ProviderWork::ScriptTransfer)
    {
        ++s_failures.scriptTransfers;
        work = "script transfer";
    }
    else if (aWork == ProviderWork::TrainingDeposit)
    {
        ++s_failures.trainingDeposits;
        work = "training deposit";
    }
    else
        ++s_failures.stockReturns;
    spdlog::warn("Abandoned {} for unavailable holder {:X} after exhausting retries", work,
                 static_cast<uint64_t>(aProvider));
}

bool MovingPlayerStack(uint32_t aFrom, uint32_t aTo, uint32_t aItem)
{
    return aFrom && aFrom == s_moving.from && aTo == s_moving.to && aItem == s_moving.item;
}

std::optional<HolderRead> Containers::Access(const HolderTarget& aTarget, const HolderEdit* apEdit, bool aPrepare)
{
    if (!InWorld() || ReadingMenu())
        return {};
    // GiftMenu borrows lists too. It has no ItemMenuWatch rebuild, so edits wait for its close.
    if (const auto* ui = UI::Get(); (apEdit || aPrepare) && ui && ui->GetMenuOpen("GiftMenu"))
        return {};
    if (aTarget.copy)
    {
        const auto actor = m_actors.Resolve(*aTarget.copy);
        return Visit(actor.Get(), aTarget, apEdit, aPrepare);
    }

    uint32_t handle = aTarget.handle;
    if (!handle)
    {
        if (aTarget.id.life != LifeId{} || aTarget.form >= 0xff000000)
            return HolderRead{};
        auto* placed = Cast<TESObjectREFR>(TESForm::GetById(aTarget.form));
        if (!placed || placed->formType != FormType::Reference || placed->IsDeleted())
            return HolderRead{};
        handle = placed->GetHandle().handle.iBits;
    }
    ENGINE_FUNCTION(resolve, 17201);
    TESObjectREFR* ref{};
    resolve(handle, ref);
    auto result = Visit(ref, aTarget, apEdit, aPrepare);
    if (ref)
        ref->handleRefObject.DecRefHandle();
    return result;
}

std::optional<HolderRead> Containers::Read(const HolderTarget& aTarget)
{
    return Access(aTarget, nullptr);
}

std::optional<HolderRead> Containers::PrepareHolder(const HolderTarget& aTarget)
{
    return Access(aTarget, nullptr, true);
}

std::optional<HolderRead> Containers::Change(const HolderTarget& aTarget, const HolderEdit& aEdit)
{
    return Access(aTarget, &aEdit);
}
} // namespace Coop::Native
