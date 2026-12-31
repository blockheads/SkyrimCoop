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

// Out of the player's bag, into the holder.
bool Stores(const HolderEdit& aEdit)
{
    return aEdit.player && aEdit.player->store;
}

int32_t Remove(TESObjectREFR& aFrom, const HolderEdit& aEdit, TESObjectREFR* apTo, int32_t& aUnit)
{
    const auto requested = Stores(aEdit) ? aEdit.delta : -aEdit.delta;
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
        static_assert(static_cast<HolderReason>(ITEM_REMOVE_REASON::kSelling) == HolderReason::Sale);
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
    if (apPlayer && Stores(aEdit))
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

// Whether this is still the holder the caller named.
bool Names(const HolderTarget& aTarget, const TESObjectREFR* apRef)
{
    if (!apRef || apRef == PlayerCharacter::Get() || apRef->formID != aTarget.form || apRef->IsDeleted() ||
        !apRef->baseForm || !apRef->GetContainer())
        return false;
    if (aTarget.id.life != LifeId{})
        return apRef->formType == FormType::Character && !apRef->IsDisabled();
    const bool created = apRef->IsTemporary(); // A hidden chest is filled too (19507).
    return apRef->formType == FormType::Reference && apRef->baseForm->formType == FormType::Container &&
           created == (aTarget.id.birth != ActionId{}) && (!created || aTarget.handle);
}

// 16038 rolls untouched leveled entries. 16040 alone creates an empty changes list.
// None while a menu reads the lists. Its thread can begin between any two steps.
std::optional<bool> MakeList(TESObjectREFR& aRef, bool aRoll)
{
    if (ReadingMenu())
        return {};
    if (aRoll && aRef.formType == FormType::Reference)
        aRef.InitInventoryIfRequired();
    if (ReadingMenu())
        return {};
    if (!aRef.GetContainerChanges())
        return false;
    return ReadingMenu() ? std::nullopt : std::optional{true};
}

bool ValidEdit(const HolderEdit& aEdit, const HolderTarget& aTarget)
{
    const auto& item = aEdit.item;
    const bool bound = item.HasBinding();
    if (!aEdit.delta || aEdit.delta == INT32_MIN || !item.WellFormed() || item.cannotWear ||
        (bound && (item.worn || item.wornLeft)))
        return false;
    return aEdit.player ? PlayerCharacter::Get() && (bound || !aTarget.copy) : !bound;
}

// The lists still hold exactly what the edit was agreed on.
bool Unchanged(const HolderRead& aBefore, const HolderEdit& aEdit, PlayerCharacter* apPlayer)
{
    const auto& item = aEdit.item;
    if (!item.HasBinding())
        return CountStack(aBefore.items, item) == aEdit.before &&
               ((!item.worn && !item.wornLeft) || (aBefore.process && aEdit.delta < 0));
    // Check both sets of whole lists before borrowing the exact source for 16059.
    if (!apPlayer || !aEdit.player || !aEdit.recheck)
        return false;
    const auto bag = Inspect(*apPlayer, apPlayer->GetHandle().handle.iBits);
    const auto count = Stores(aEdit) ? aEdit.delta : -aEdit.delta;
    return aEdit.recheck({*aEdit.player, {item, count}}, aBefore.bindings, bag.bindings);
}

std::optional<HolderRead> Edit(TESObjectREFR& aRef, uint32_t aHandle, const HolderEdit& aEdit)
{
    const bool bound = aEdit.item.HasBinding();
    auto* player = aEdit.player ? PlayerCharacter::Get() : nullptr;
    if (player && !CanEditPlayerBag())
        return {};
    const ItemMenuWatch::Change listed(&aRef);
    const ItemMenuWatch::Change carried(player);
    // 19689 on an untouched container returns early without changes (16039). Create them first (16040).
    const auto made = MakeList(aRef, false);
    if (!made)
        return {};
    if (!*made)
        return HolderRead{};
    const bool ready = !player || (!bound && !Stores(aEdit)) ||
                       ((!bound || player->currentProcess) && player->GetContainerChanges());
    if (ReadingMenu())
        return {};
    auto before = Inspect(aRef, aHandle);
    if (ReadingMenu())
        return {};
    if (!ready || !Unchanged(before, aEdit, player))
        return before;
    if (ReadingMenu())
        return {};

    int32_t unit{};
    const auto attempted = Write(aRef, aEdit, player, unit);
    if (!attempted)
        return ReadingMenu() ? std::nullopt : std::optional{std::move(before)};
    // Only the pinned references survive the write. Read back the new lists from scratch.
    auto after = Inspect(aRef, aHandle);
    after.attempted = attempted;
    after.giftUnit = unit;
    if (bound && player && player == PlayerCharacter::Get())
        after.playerBindings = Inspect(*player, player->GetHandle().handle.iBits).bindings;
    return after;
}

std::optional<HolderRead> Visit(TESObjectREFR* apRef, const HolderTarget& aTarget, const HolderEdit* apEdit,
                                bool aPrepare)
{
    const auto handle = Names(aTarget, apRef) ? apRef->GetHandle().handle.iBits : 0;
    if (!handle || (aTarget.handle && handle != aTarget.handle))
        return HolderRead{};
    if (aPrepare && !apRef->FindContainerChanges())
    {
        const ItemMenuWatch::Change listed(apRef);
        const auto made = MakeList(*apRef, true);
        if (!made)
            return {};
        if (!*made)
            return HolderRead{};
    }
    if (!apEdit)
        return Inspect(*apRef, handle);
    return ValidEdit(*apEdit, aTarget) ? Edit(*apRef, handle, *apEdit) : HolderRead{};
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
        if (aTarget.id.life != LifeId{} || IsCreated(aTarget.form))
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
    if (!IsFileForm(aForm) || !game || !game->IsSavingOrLoading())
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
