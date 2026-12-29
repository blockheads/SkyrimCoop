#include <Forms/TESBoundObject.h>
#include <Forms/TESFaction.h>
#include <Functions/Core.h>
#include <Interface/ItemMenuWatch.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <SaveLoad.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Holders/Containers.h>
#include <adapters/Holders/MenuAccess.h>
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

HolderRead Inspect(TESObjectREFR& aRef, uint32_t aHandle)
{
    HolderRead result{.handle = aHandle, .loaded = aRef.GetNiNode() != nullptr};
    if (aRef.formType == FormType::Character)
    {
        const auto& actor = static_cast<const Actor&>(aRef);
        result.process = actor.currentProcess != nullptr;
        result.dead = actor.IsDead();
        const auto* faction = actor.currentVendorFaction;
        if (faction && faction->merchantContainer)
            result.vendorChest = faction->merchantContainer->formID;
    }
    // 11810 for a leveled NPC's placed base, 20194 for a container.
    if (const auto* owner = aRef.GetItemsOwner(); owner && !owner->IsTemporary())
        result.owner = ItemId{owner->formID};

    ReadHolderStacks(aRef, result.items, result.bindings);
    return result;
}

// The engine may destroy this exact list during the move. 15995 only borrows the first node.
int32_t GiftUnit(TESBoundObject* apBase, ExtraDataList* apList, int32_t aCount)
{
    GameList<ExtraDataList> node{};
    node.entry.data = apList;
    ExtraContainerChanges::Entry entry{apBase, apList ? &node : nullptr, aCount, {}};
    ENGINE_FUNCTION(value, 15995);
    return value(&entry);
}

int32_t Remove(TESObjectREFR& aFrom, const HolderEdit& aEdit, TESObjectREFR* apTo, int32_t& aUnit)
{
    const auto requested = aEdit.player && aEdit.player->store ? aEdit.delta : -aEdit.delta;
    const auto selected = FindRemoval(aFrom, aEdit.item);
    if (requested <= 0 || !selected.base || !HeldBase(*selected.base) || ReadingMenu())
        return 0;
    if (aEdit.item.HasBinding() && (!selected.list || selected.count != requested))
        return 0;

    const auto count = std::min(requested, selected.count);
    if (aEdit.giftFilter)
    {
        if (!MatchesGiftFilter(*aEdit.giftFilter, selected.base))
            return 0;
        aUnit = GiftUnit(selected.base, selected.list, count);
    }
    if (apTo && aEdit.player)
    {
        // 16059 supplies both references to 16149 and moves the source's real list.
        const auto reason = static_cast<ITEM_REMOVE_REASON>(aEdit.player->reason);
        const ScopedSet moving(s_moving, PlayerMove{aFrom.formID, apTo->formID, selected.base->formID});
        aFrom.RemoveItem(selected.base, count, reason, selected.list, apTo);
    }
    else
        aFrom.RemoveItem(selected.base, count, ITEM_REMOVE_REASON::kRemove, selected.list, nullptr);
    return count;
}

int32_t Write(TESObjectREFR& aRef, const HolderEdit& aEdit, PlayerCharacter* apPlayer, int32_t& aUnit)
{
    if (apPlayer && aEdit.player && aEdit.player->store)
        return Remove(*apPlayer, aEdit, &aRef, aUnit);
    if (aEdit.delta < 0)
        return Remove(aRef, aEdit, apPlayer, aUnit);
    if (apPlayer)
        return 0;

    const StackBase resolved(aEdit.item);
    auto* base = resolved.Get();
    if (!base || !HeldBase(*base) || ReadingMenu())
        return 0;
    if (aEdit.giftFilter && !MatchesGiftFilter(*aEdit.giftFilter, base))
        return 0;
    if (PlainStack(aEdit.item))
    {
        if (aEdit.giftFilter)
            aUnit = GiftUnit(base, nullptr, aEdit.delta);
        aRef.AddObjectToContainer(base, nullptr, aEdit.delta, nullptr);
        return aEdit.delta;
    }
    // 16053 merges matching decorated stacks. ExtraCount is signed 16-bit.
    const auto count = std::min(aEdit.delta, INT16_MAX - aEdit.before);
    if (count <= 0)
        return 0;
    auto* list = MakeStackList(aEdit.item, count);
    if (!list)
        return 0;
    if (aEdit.giftFilter)
        aUnit = GiftUnit(base, list, count);
    aRef.AddObjectToContainer(base, list, count, nullptr);
    return count;
}

std::optional<HolderRead> Visit(TESObjectREFR* apRef, const HolderTarget& aTarget, const HolderEdit* apEdit,
                                bool aPrepare)
{
    if (!apRef || apRef == PlayerCharacter::Get() || apRef->formID != aTarget.form || apRef->IsDeleted() ||
        !apRef->baseForm || !apRef->GetContainer())
        return HolderRead{};
    if (aTarget.id.life == LifeId{})
    {
        if (apRef->formType != FormType::Reference || apRef->baseForm->formType != FormType::Container ||
            apRef->IsTemporary() != (aTarget.id.birth != ActionId{}) || (apRef->IsTemporary() && !aTarget.handle))
            return HolderRead{};
    }
    else if (apRef->formType != FormType::Character || apRef->IsDisabled()) // a hidden chest is filled too (19507)
        return HolderRead{};

    const auto handle = apRef->GetHandle().handle.iBits;
    if (!handle || (aTarget.handle && handle != aTarget.handle))
        return HolderRead{};
    static_assert(static_cast<HolderReason>(ITEM_REMOVE_REASON::kSelling) == HolderReason::Sale);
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
        return Inspect(*apRef, handle);

    const auto& item = apEdit->item;
    const bool bound = item.HasBinding();
    if (!apEdit->delta || apEdit->delta == INT32_MIN || !item.WellFormed() || item.cannotWear ||
        (bound && (!apEdit->player || item.worn || item.wornLeft)))
        return HolderRead{};

    auto* player = apEdit->player ? PlayerCharacter::Get() : nullptr;
    if (apEdit->player && (!player || (aTarget.copy && !bound)))
        return HolderRead{};
    if (player && !CanEditPlayerBag())
        return {};
    const ItemMenuWatch::Change listed(apRef);
    const ItemMenuWatch::Change carried(player);
    if (ReadingMenu())
        return {};
    // 19689 on an untouched container returns early without changes (16039). Create them first (16040).
    if (!apRef->GetContainerChanges())
        return HolderRead{};
    if (ReadingMenu())
        return {};
    bool ready = true;
    if (player && apEdit->player && (bound || apEdit->player->store))
        ready = (!bound || player->currentProcess) && player->GetContainerChanges();
    if (ReadingMenu())
        return {};

    auto before = Inspect(*apRef, handle);
    if (ReadingMenu())
        return {};
    if (!ready)
        return before;
    if (bound)
    {
        // Check both sets of whole lists before borrowing the exact source for 16059.
        if (!player || !apEdit->recheck)
            return before;
        const auto bag = Inspect(*player, player->GetHandle().handle.iBits);
        const auto action = *apEdit->player;
        const auto count = action.store ? apEdit->delta : -apEdit->delta;
        if (!apEdit->recheck({action, {item, count}}, before.bindings, bag.bindings))
            return before;
    }
    else
    {
        const auto row = before.items.find(item);
        if ((row == before.items.end() ? 0 : row->second) != apEdit->before ||
            ((item.worn || item.wornLeft) && (!before.process || apEdit->delta > 0)))
            return before;
    }

    if (ReadingMenu())
        return {};
    int32_t unit{};
    const auto attempted = Write(*apRef, *apEdit, player, unit);
    if (!attempted)
    {
        if (ReadingMenu())
            return {};
        return before;
    }
    // Only the pinned references survive the write. Read back the new lists from scratch.
    auto after = Inspect(*apRef, handle);
    after.attempted = attempted;
    after.giftUnit = unit;
    if (bound && player && player == PlayerCharacter::Get())
        after.playerBindings = Inspect(*player, player->GetHandle().handle.iBits).bindings;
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
    // GiftMenu borrows the provider and player's lists. An ordinary chest edit for a guest uses neither.
    const bool borrowed = aTarget.id.life != LifeId{} || (apEdit && apEdit->player);
    if (borrowed && (apEdit || aPrepare) && GiftOpen())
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
    const HeldRef held(handle);
    return Visit(held.Get(), aTarget, apEdit, aPrepare);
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

void Containers::RecordLoadRoll(uint32_t aForm)
{
    const auto* game = BGSSaveLoadGame::Get();
    if (!aForm || aForm >= 0xff000000 || !game || !game->IsSavingOrLoading())
        return;
    std::scoped_lock lock(m_loadRollsMutex);
    m_loadRolls.insert(aForm);
}

std::vector<uint32_t> Containers::LoadRolls()
{
    std::scoped_lock lock(m_loadRollsMutex);
    return {m_loadRolls.begin(), m_loadRolls.end()};
}
} // namespace Coop::Native
