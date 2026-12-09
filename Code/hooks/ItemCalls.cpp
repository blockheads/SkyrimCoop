#include <EquipManager.h>
#include <AI/AIProcess.h>
#include <core/ItemIds.h>
#include <items/Overrides.h>
#include <core/FormIds.h>
#include <References.h>
#include <items/ItemChanges.h>
#include <ExtraData/ExtraOwnership.h>
#include <Papyrus/GuestScripts.h>
#include <ContainerCount.h>
#include <ExtraData/ExtraCharge.h>
#include <ExtraData/ExtraCount.h>
#include <ExtraData/ExtraEnchantment.h>
#include <ExtraData/ExtraHealth.h>
#include <ExtraData/ExtraPoison.h>
#include <ExtraData/ExtraTextDisplayData.h>
#include <Forms/EnchantmentItem.h>
#include <Forms/AlchemyItem.h>
#include <DefaultObjectManager.h>
#include <Utils.h>
#include <ItemCalls.h>
#include <Forms/MagicItem.h>
#include <Memory.h>
#include <TES.h>
#include <RTTI.h>
#include <BGSCreatedObjectManager.h>
#include <VersionDb.h>
#include <Functions/SaveLoad.h>
#include <ExtraData/ExtraDataList.h>
#include <ExtraData/ExtraAliasInstanceArray.h>
#include <Forms/BGSBaseAlias.h>
#include <Forms/TESQuest.h>
#include <items/PartyItems.h>
#include <cstring>
#include <Functions/References.h>
#include <ActorExtension.h>

extern thread_local bool g_forceAnimation;

Inventory ItemCalls::GetActorInventory(const Actor& acActor) noexcept
{
    Inventory inventory = ItemCalls::GetInventory(acActor);

    inventory.CurrentMagicEquipment = ItemCalls::GetMagicEquipment(acActor);

    return inventory;
}

MagicEquipment ItemCalls::GetMagicEquipment(const Actor& acActor) noexcept
{
    MagicEquipment equipment;

    // The spells its hands hold (AIProcess::equippedObject), as a load leaves them (37652): a cast only selects one
    // (selectedSpells); without a process, the selection.
    for (uint32_t hand = 0; hand < 2; ++hand)
    {
        const TESForm* cpSpell = acActor.magicItems[hand];
        if (acActor.currentProcess)
        {
            const TESForm* cpHeld = acActor.currentProcess->equippedObject[hand];
            cpSpell = cpHeld && Cast<SpellItem>(cpHeld) ? cpHeld : nullptr;
        }
        (hand ? equipment.RightHandSpell : equipment.LeftHandSpell) = cpSpell ? ToSession(cpSpell->formID).value_or(GameId{}) : GameId{};
    }

    const uint32_t shoutId = acActor.equippedShout ? acActor.equippedShout->formID : 0;
    equipment.Shout = ToSession(shoutId).value_or(GameId{});

    return equipment;
}

Inventory ItemCalls::GetEquipment(const Actor& acActor) noexcept
{
    Inventory inventory = ItemCalls::GetInventory(acActor);
    std::erase_if(inventory.Entries, [](const auto& entry) { return !entry.IsWorn(); });
    inventory.CurrentMagicEquipment = ItemCalls::GetMagicEquipment(acActor);
    return inventory;
}

void ItemCalls::SetActorInventory(Actor& aActor, const Inventory& acInventory) noexcept
{
    spdlog::info("Setting inventory for actor {:X}", aActor.formID);

    // The UnEquipAll() that used to be here is redundant,
    // as RemoveAllItems() unequips every item if needed.
    // Placing this UnEquipAll() here seems to trigger a Skyrim bug/race.

    Inventory currentInventory = ItemCalls::GetActorInventory(aActor);

    if (!ExtensionOf(aActor)->IsPlayer() && std::ranges::any_of(currentInventory.Entries, &Inventory::Entry::IsQuestItem))
        ItemCalls::SetInventoryRetainingQuestItems(aActor, currentInventory, acInventory);
    else
        ItemCalls::SetInventory(aActor, acInventory);

    ItemCalls::SetMagicEquipment(aActor, acInventory.CurrentMagicEquipment);
}

void ItemCalls::SetMagicEquipment(Actor& aActor, const MagicEquipment& acEquipment) noexcept
{
    auto* pEquipManager = EquipManager::Get();

    if (acEquipment.LeftHandSpell)
    {
        uint32_t mainHandWeaponId = ToGame(acEquipment.LeftHandSpell);
        spdlog::debug("Setting left hand spell: {:X}", mainHandWeaponId);
        ItemCalls::EquipSpell(*pEquipManager, &aActor, TESForm::GetById(mainHandWeaponId), 0);
    }

    if (acEquipment.RightHandSpell)
    {
        uint32_t secondaryHandWeaponId = ToGame(acEquipment.RightHandSpell);
        spdlog::debug("Setting right hand spell: {:X}", secondaryHandWeaponId);
        ItemCalls::EquipSpell(*pEquipManager, &aActor, TESForm::GetById(secondaryHandWeaponId), 1);
    }

    if (acEquipment.Shout)
    {
        uint32_t shoutId = ToGame(acEquipment.Shout);
        spdlog::debug("Setting shout: {:X}", shoutId);
        ItemCalls::EquipShout(*pEquipManager, &aActor, TESForm::GetById(shoutId));
    }
}

void ItemCalls::UnEquipAll(Actor& aActor) noexcept
{
    // Worn stacks and the hands' spells (38899), then the voice slot: a shout or a power (38904 clears it, 38770).
    ItemCalls::UnequipAll(*EquipManager::Get(), &aActor);
    if (aActor.equippedShout)
        ItemCalls::UnEquipShout(*EquipManager::Get(), &aActor, aActor.equippedShout);
}

void ItemCalls::SetWeaponDrawnEx(Actor& aActor, bool aDraw) noexcept
{
    spdlog::debug("Setting weapon drawn: {:X}:{}, current state: {}", aActor.formID, aDraw, aActor.actorState.IsWeaponDrawn());

    // A copy's own draw/sheathe actions are refused, so a request the engine made for it can stay
    // pending (1 wants to draw, 4 wants to sheathe) and swallow every new one: settle it back to
    // what the actor shows first.
    if (aActor.actorState.GetWeaponState() == 1)
        aActor.actorState.SetWeaponStateFlags(0);
    else if (aActor.actorState.GetWeaponState() == 4)
        aActor.actorState.SetWeaponStateFlags(3);

    // Already sheathed: nothing to play, and the toggle below could strand the flag at "drawn".
    if (!aDraw && !aActor.actorState.IsWeaponDrawn())
        return;

    // The game ignores a draw for an actor already flagged drawn, so flip the flag first to make
    // it play the draw again.
    if (aActor.actorState.IsWeaponDrawn() == aDraw)
    {
        aActor.actorState.SetWeaponDrawn(!aDraw);

        spdlog::debug("Setting weapon drawn after update: {:X}:{}, current state: {}", aActor.formID, aDraw, aActor.actorState.IsWeaponDrawn());
    }

    const ScopedSet cScope(g_forceAnimation, true);
    aActor.SetWeaponDrawn(aDraw);
}

void ItemCalls::DropOrPickUpObject(Actor& aActor, const Inventory::Entry& arEntry, NiPoint3* apLocation, NiPoint3* apRotation) noexcept
{
    ExtraDataList* pExtraData = ItemCalls::GetExtraDataFromItem(arEntry);

    const uint32_t objectId = ItemForm(arEntry.BaseId);
    TESBoundObject* pObject = Cast<TESBoundObject>(TESForm::GetById(objectId));
    if (!pObject)
    {
        spdlog::warn("Object to drop not found, {:X}:{:X}.", arEntry.BaseId.ModId, arEntry.BaseId.BaseId);
        return;
    }

    if (arEntry.Count < 0)
        ItemCalls::DropObject(aActor, pObject, pExtraData, -arEntry.Count, apLocation, apRotation);
    // TODO: pick up
}

void ItemCalls::FixVampireLordModel(Actor& aActor) noexcept
{
    TESBoundObject* pObject = Cast<TESBoundObject>(TESForm::GetById(0x2011a84));
    if (!pObject)
        return;

    {
        const ScopedInventoryOverride _;
        aActor.AddObjectToContainer(pObject, nullptr, 1, nullptr);
    }

    ItemCalls::Equip(*EquipManager::Get(), &aActor, pObject, nullptr, 1, nullptr, false, true, false, false);

    const ScopedSet cScope(g_forceAnimation, true);

    BSFixedString str("isLevitating");
    uint32_t isLevitating = aActor.GetAnimationVariableInt(&str);
    spdlog::critical("isLevitating {}", isLevitating);

    // By default, a loaded vampire lord is not levitating.
    if (isLevitating)
    {
        BSFixedString levitation("LevitationToggle");
        aActor.SendAnimationEvent(&levitation);
    }

    // TODO: weapon draw code does not seem to take care of this
    //BSFixedString weapEquip("WeapEquip");
    //SendAnimationEvent(&weapEquip);

}

namespace
{
// Its read of the list's extra data: unlocked while ScopedExtraDataOverride is raised, as our callers raise it.
BSExtraData* ExtraOf(const ExtraDataList& acList, ExtraDataType aType) noexcept
{
    return ScopedExtraDataOverride::IsOverriden() ? acList.GetByTypeUnlocked(aType) : acList.GetByType(aType);
}
} // namespace

void ItemCalls::GetItemFromExtraData(Inventory::Entry& arEntry, ExtraDataList* apExtraDataList) noexcept
{
    if (const ExtraCount* pExtraCount = Cast<ExtraCount>(ExtraOf(*apExtraDataList, ExtraDataType::Count)))
    {
        arEntry.Count = pExtraCount->count;
    }

    if (const ExtraCharge* pExtraCharge = Cast<ExtraCharge>(ExtraOf(*apExtraDataList, ExtraDataType::Charge)))
    {
        arEntry.ExtraCharge = pExtraCharge->fCharge;
    }

    if (const ExtraEnchantment* pExtraEnchantment = Cast<ExtraEnchantment>(ExtraOf(*apExtraDataList, ExtraDataType::Enchantment)))
    {
        Utils::Assert(pExtraEnchantment->pEnchantment, "Null enchantment in ExtraEnchantment");

        arEntry.ExtraEnchantId = ToSessionOrCreated(pExtraEnchantment->pEnchantment->formID).value_or(GameId{});

        if (pExtraEnchantment->pEnchantment->formID & 0xFF000000)
        {
            arEntry.EnchantData.Effects = ItemCalls::SessionEffects(*pExtraEnchantment->pEnchantment).value_or(std::vector<Inventory::EffectItem>{});

            const uint32_t objectId = ToGame(arEntry.BaseId);
            const TESForm* pObject = TESForm::GetById(objectId);
            if (pObject)
                arEntry.EnchantData.IsWeapon = pObject->formType == FormType::Weapon;
        }

        arEntry.ExtraEnchantCharge = pExtraEnchantment->usCharge;
        arEntry.ExtraEnchantRemoveUnequip = pExtraEnchantment->bRemoveOnUnequip;
    }

    if (const ExtraHealth* pExtraHealth = Cast<ExtraHealth>(ExtraOf(*apExtraDataList, ExtraDataType::Health)))
    {
        arEntry.ExtraHealth = pExtraHealth->fHealth;
    }

    if (const ExtraPoison* pExtraPoison = Cast<ExtraPoison>(ExtraOf(*apExtraDataList, ExtraDataType::Poison)))
    {
        Utils::Assert(pExtraPoison->pPoison, "Null poison in ExtraPoison");
        if (pExtraPoison && pExtraPoison->pPoison)
        {
            arEntry.ExtraPoisonId = ItemId(pExtraPoison->pPoison->formID).value_or(GameId{});
            arEntry.ExtraPoisonCount = pExtraPoison->uiCount;
        }
    }

    if (const ExtraSoul* pExtraSoul = Cast<ExtraSoul>(ExtraOf(*apExtraDataList, ExtraDataType::Soul)))
    {
        arEntry.ExtraSoulLevel = static_cast<int32_t>(pExtraSoul->cSoul);
    }

    // A player's name, without the temper suffix the engine appends.
    if (const auto* pText = static_cast<const ExtraTextDisplayData*>(ExtraOf(*apExtraDataList, ExtraDataType::TextDisplayData));
        pText && pText->iOwnerInstance == ExtraTextDisplayData::kCustomName && pText->DisplayName.data)
    {
        const std::string_view cName(pText->DisplayName.data);
        arEntry.ExtraName = std::string(cName.substr(0, pText->usCustomNameLength ? pText->usCustomNameLength : cName.size()));
    }

    if (const auto* pOwnership = static_cast<const ExtraOwnership*>(ExtraOf(*apExtraDataList, ExtraDataType::Ownership));
        pOwnership && pOwnership->owner)
        arEntry.ExtraOwner = ToSession(pOwnership->owner->formID).value_or(GameId{}); // a created owner: none

    arEntry.ExtraWorn = apExtraDataList->Contains(ExtraDataType::Worn);
    arEntry.ExtraWornLeft = apExtraDataList->Contains(ExtraDataType::WornLeft);

    arEntry.IsQuestItem = apExtraDataList->HasQuestObjectAlias();
}

ExtraDataList* ItemCalls::GetExtraDataFromItem(const Inventory::Entry& arEntry, bool aCounted) noexcept
{
    if (!arEntry.ContainsExtraData())
        return nullptr;

    ExtraDataList* pExtraDataList = ExtraDataList::New();
    ItemCalls::SetItemExtraData(*pExtraDataList, arEntry);
    // A list stands for one item unless it holds a count: adding 2 with a list of none adds one plain.
    if (aCounted && arEntry.Count > 1)
        pExtraDataList->SetCount(static_cast<uint16_t>(std::min(arEntry.Count, 0xFFFF)));

    if (arEntry.ExtraWorn)
        pExtraDataList->SetWorn(false);
    if (arEntry.ExtraWornLeft)
        pExtraDataList->SetWorn(true);

    if (pExtraDataList->data == nullptr)
    {
        Memory::Delete(pExtraDataList->bitfield);
        Memory::Delete(pExtraDataList);
        pExtraDataList = nullptr;
    }

    return pExtraDataList;
}

void ItemCalls::SetItemExtraData(ExtraDataList& aList, const Inventory::Entry& acEntry) noexcept
{
    if (acEntry.ExtraCharge > 0.f)
        aList.SetChargeData(acEntry.ExtraCharge);

    if (acEntry.ExtraEnchantId)
    {
        EnchantmentItem* pEnchantment = nullptr;
        if (acEntry.ExtraEnchantId.ModId == 0xFFFFFFFF)
            pEnchantment = ItemCalls::CreateEnchantment(acEntry.EnchantData);
        else
            pEnchantment = Cast<EnchantmentItem>(TESForm::GetById(ToGame(acEntry.ExtraEnchantId)));

        Utils::Assert(pEnchantment, "No Enchantment created or found.");
        if (pEnchantment)
            aList.SetEnchantmentData(pEnchantment, acEntry.ExtraEnchantCharge, acEntry.ExtraEnchantRemoveUnequip);
    }

    // A player-made poison by its recipe (ItemIds).
    if (acEntry.ExtraPoisonId)
        if (AlchemyItem* pPoison = Cast<AlchemyItem>(TESForm::GetById(ItemForm(acEntry.ExtraPoisonId))))
            aList.SetPoison(pPoison, acEntry.ExtraPoisonCount);

    if (acEntry.ExtraHealth > 0.f)
        aList.SetHealth(acEntry.ExtraHealth);

    if (acEntry.ExtraSoulLevel > 0 && acEntry.ExtraSoulLevel <= 5)
        aList.SetSoulData(static_cast<SOUL_LEVEL>(acEntry.ExtraSoulLevel));

    if (!acEntry.ExtraName.empty())
        aList.SetCustomName(acEntry.ExtraName.c_str());

    if (acEntry.ExtraOwner != GameId{})
        if (TESForm* pOwner = TESForm::GetById(ToGame(acEntry.ExtraOwner)))
            aList.SetOwner(pOwner);
}

ExtraDataList* ItemCalls::FindCarriedStack(const TESObjectREFR& acReference, TESBoundObject& aObject, const Inventory::Entry& acEntry) noexcept
{
    if (!acEntry.ContainsExtraData())
        return nullptr;
    const auto* pChanges = acReference.GetContainerChanges();
    if (!pChanges || !pChanges->entries)
        return nullptr;
    std::vector<ExtraDataList*> lists;
    std::vector<Inventory::Entry> stacks;
    for (const auto* pEntry : *pChanges->entries)
        if (pEntry && pEntry->form == &aObject && pEntry->dataList)
            for (ExtraDataList* pList : *pEntry->dataList)
                if (pList)
                {
                    Inventory::Entry stack{};
                    stack.BaseId = acEntry.BaseId;
                    {
                        const ScopedExtraDataOverride _;
                        ItemCalls::GetItemFromExtraData(stack, pList);
                    }
                    lists.push_back(pList);
                    stacks.push_back(std::move(stack));
                }
    const auto cFound = ItemChanges::FindStack(stacks, acEntry);
    return cFound ? lists[*cFound] : nullptr;
}

Inventory ItemCalls::GetInventory(const TESObjectREFR& acReference) noexcept
{
    return ItemCalls::GetInventory(acReference, [](TESForm& /*aForm*/) { return true; });
}

Inventory ItemCalls::GetInventory(const TESObjectREFR& acReference, const std::function<bool(TESForm&)>& aFilter) noexcept
{
    Inventory inventory{};

    if (const TESContainer* pBaseContainer = acReference.GetContainer())
    {
        for (uint32_t i = 0; i < pBaseContainer->count; i++)
        {
            const TESContainer::Entry* pGameEntry = pBaseContainer->entries[i];
            if (!pGameEntry || !pGameEntry->form)
            {
                spdlog::warn("Entry or form for inventory item is null.");
                continue;
            }

            if (!aFilter(*pGameEntry->form))
                continue;

            Inventory::Entry entry;
            entry.BaseId = ItemId(pGameEntry->form->formID).value_or(GameId{});
            entry.Count = static_cast<int32_t>(pGameEntry->count);

            inventory.Entries.push_back(std::move(entry));
        }
    }

    Inventory extraInventory{};

    auto pExtraContChangesEntries = acReference.GetContainerChanges()->entries;
    for (auto pGameEntry : *pExtraContChangesEntries)
    {
        if (!pGameEntry)
            continue;

        if (!aFilter(*pGameEntry->form))
            continue;

        Inventory::Entry entry{};
        entry.BaseId = ItemId(pGameEntry->form->formID).value_or(GameId{});
        entry.Count = pGameEntry->count;

        for (ExtraDataList* pExtraDataList : *pGameEntry->dataList)
        {
            if (!pExtraDataList)
                continue;

            Inventory::Entry innerEntry;
            innerEntry.BaseId = entry.BaseId;
            innerEntry.Count = 1;

            ItemCalls::GetItemFromExtraData(innerEntry, pExtraDataList);

            entry.Count -= innerEntry.Count;

            extraInventory.Entries.push_back(std::move(innerEntry));
        }

        if (entry.Count != 0)
            extraInventory.Entries.push_back(std::move(entry));
    }

    Inventory minimizedExtraInventory{};

    for (const auto& entry : extraInventory.Entries)
    {
        const auto duplicate = std::find_if(minimizedExtraInventory.Entries.begin(), minimizedExtraInventory.Entries.end(), [entry](const Inventory::Entry& newEntry) { return newEntry.CanBeMerged(entry); });

        if (duplicate == std::end(minimizedExtraInventory.Entries))
        {
            minimizedExtraInventory.Entries.push_back(entry);
            continue;
        }

        duplicate->Count += entry.Count;
    }

    for (auto& entry : minimizedExtraInventory.Entries)
    {
        if (entry.ContainsExtraData())
            continue;

        const auto duplicate = std::find_if(inventory.Entries.begin(), inventory.Entries.end(), [entry](const Inventory::Entry& newEntry) { return newEntry.CanBeMerged(entry); });

        if (duplicate == std::end(inventory.Entries))
            continue;

        entry.Count += duplicate->Count;
        duplicate->Count = 0;
    }

    inventory.Entries.insert(inventory.Entries.end(), minimizedExtraInventory.Entries.begin(), minimizedExtraInventory.Entries.end());

    std::erase_if(inventory.Entries, [](const auto& entry) { return entry.Count == 0; });

    return inventory;
}

void ItemCalls::SetInventory(TESObjectREFR& aReference, const Inventory& aInventory) noexcept
{
    spdlog::debug("Setting inventory for {:X}", aReference.formID);

    const ScopedInventoryOverride _;

    ItemCalls::RemoveAllItems(aReference);

    for (const Inventory::Entry& entry : aInventory.Entries)
    {
        if (entry.Count != 0)
            ItemCalls::AddOrRemoveItem(aReference, entry, true);
    }
}

std::vector<uint32_t> ItemCalls::RemoveNonQuestItems(TESObjectREFR& aReference, Inventory& aCurrentInventory) noexcept
{
    const ScopedEquipOverride equipOverride_;

    std::vector<uint32_t> questEntries{};

    for (auto& entry : aCurrentInventory.Entries)
    {
        if (entry.IsQuestItem)
        {
            const uint32_t gameId = ItemForm(entry.BaseId);
            questEntries.emplace_back(gameId);
            continue;
        }

        if (entry.Count <= 0)
            continue;

        entry.Count = -entry.Count;
        ItemCalls::AddOrRemoveItem(aReference, entry, true);
    }

    return questEntries;
}

void ItemCalls::SetInventoryRetainingQuestItems(TESObjectREFR& aReference, Inventory& aCurrentInventory, const Inventory& acSourceInventory) noexcept
{
    spdlog::debug("Setting inventory for {:X}", aReference.formID);

    const ScopedInventoryOverride _;

    // Remove all non-quest items first
    std::vector<uint32_t> questItemIds = ItemCalls::RemoveNonQuestItems(aReference, aCurrentInventory);

    for (const auto& entry : acSourceInventory.Entries)
    {
        const uint32_t gameId = ItemForm(entry.BaseId);

        // If the item is not in the list of quest items, add it
        if (std::find(questItemIds.begin(), questItemIds.end(), gameId) == questItemIds.end() && entry.Count != 0)
            ItemCalls::AddOrRemoveItem(aReference, entry, true);
    }
}

void ItemCalls::AddOrRemoveItem(TESObjectREFR& aReference, const Inventory::Entry& arEntry, bool /*aIsSettingInventory*/) noexcept
{
    const uint32_t objectId = ItemForm(arEntry.BaseId);
    TESBoundObject* pObject = Cast<TESBoundObject>(TESForm::GetById(objectId));
    if (!pObject)
    {
        spdlog::warn("{}: Object to add not found, {:X}:{:X}.", __FUNCTION__, arEntry.BaseId.ModId, arEntry.BaseId.BaseId);
        return;
    }

    // A removal names the carried stack by its own list (16059 takes from no other); an add builds one from the entry.
    ExtraDataList* pExtraDataList = arEntry.Count > 0 ? ItemCalls::GetExtraDataFromItem(arEntry, true) : ItemCalls::FindCarriedStack(aReference, *pObject, arEntry);
    if (arEntry.Count < 0 && arEntry.ContainsExtraData() && !pExtraDataList)
    {
        spdlog::warn("{}: {:X} carries no stack of {:X} like the one to remove", __FUNCTION__, aReference.formID, pObject->formID);
        return;
    }

    if (arEntry.Count > 0)
    {
        bool isWorn = false;
        bool isWornLeft = false;
        if (pExtraDataList)
        {
            isWorn = pExtraDataList->Contains(ExtraDataType::Worn);
            isWornLeft = pExtraDataList->Contains(ExtraDataType::WornLeft);
        }

        spdlog::debug("Adding item {:X}, count {}", pObject->formID, arEntry.Count);
        aReference.AddObjectToContainer(pObject, pExtraDataList, arEntry.Count, nullptr);

        // Not force-equipped (abForceEquip, Papyrus EquipItem's abPreventRemoval): the player could never take it off (S7).
        if (isWorn)
            ItemCalls::Equip(*EquipManager::Get(), Cast<Actor>(&aReference), pObject, nullptr, arEntry.Count, DefaultObjectManager::Get().rightEquipSlot, false, false, false, false);
        else if (isWornLeft)
            ItemCalls::Equip(*EquipManager::Get(), Cast<Actor>(&aReference), pObject, nullptr, arEntry.Count, DefaultObjectManager::Get().leftEquipSlot, false, false, false, false);
    }
    else if (arEntry.Count < 0)
    {
        spdlog::debug("Removing item {:X}, count {}", pObject->formID, -arEntry.Count);
        aReference.RemoveItem(pObject, -arEntry.Count, ITEM_REMOVE_REASON::kRemove, pExtraDataList, nullptr);
    }

    aReference.UpdateItemList(nullptr);
}

// ContainerCount's rule (engine/ContainerCount.h), read from the changes: not 16108 (16214's entry at 0 reads as one).
std::optional<int32_t> ItemCalls::GetContainerCount(const TESObjectREFR& acReference, TESBoundObject* apItem) noexcept
{
    const TESContainer* pContainer = acReference.GetContainer();
    if (!apItem || !pContainer)
        return std::nullopt;
    const int32_t cBase = std::abs(static_cast<int32_t>(pContainer->GetItemCount(apItem))); // 14529 returns an int
    std::optional<int32_t> entry;
    bool rolled = false;
    if (const auto* pChanges = acReference.FindContainerChanges(); pChanges && pChanges->entries)
        for (const auto* pEntry : *pChanges->entries)
            if (pEntry && pEntry->form == apItem)
            {
                entry = pEntry->count;
                if (pEntry->dataList)
                    for (const auto* pList : *pEntry->dataList)
                        rolled = rolled || (pList && pList->Contains(ExtraDataType::LeveledItem));
                break;
            }
    return ContainerCount(cBase, entry, rolled);
}

bool ItemCalls::SetContainerCount(TESObjectREFR& aReference, TESBoundObject* apItem, int32_t aCount) noexcept
{
    const auto cHeld = ItemCalls::GetContainerCount(aReference, apItem);
    if (!cHeld)
        return false;
    const ScopedInventoryOverride _;
    if (aCount > *cHeld)
        aReference.AddObjectToContainer(apItem, nullptr, aCount - *cHeld, nullptr);
    else if (aCount < *cHeld)
    {
        // RemoveItem (19689) removes nothing from a container with no changes yet: made first (16040).
        aReference.GetContainerChanges();
        aReference.RemoveItem(apItem, *cHeld - aCount, ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
    }
    return true;
}

std::vector<std::pair<TESBoundObject*, int32_t>> ItemCalls::GetContainerItems(const TESObjectREFR& acReference) noexcept
{
    std::vector<std::pair<TESBoundObject*, int32_t>> items;
    const TESContainer* pContainer = acReference.GetContainer();
    if (!pContainer)
        return items;
    std::vector<TESBoundObject*> forms;
    for (uint32_t i = 0; i < pContainer->count; ++i)
        if (pContainer->entries[i] && pContainer->entries[i]->form && pContainer->entries[i]->form->formType != FormType::LeveledItem)
            if (auto* pItem = Cast<TESBoundObject>(pContainer->entries[i]->form))
                forms.push_back(pItem);
    if (const auto* pChanges = acReference.FindContainerChanges(); pChanges && pChanges->entries)
        for (const auto* pEntry : *pChanges->entries)
            if (pEntry && pEntry->form)
                if (auto* pItem = Cast<TESBoundObject>(pEntry->form))
                    forms.push_back(pItem);
    for (TESBoundObject* pItem : forms)
    {
        if (std::ranges::any_of(items, [pItem](const auto& acItem) { return acItem.first == pItem; }))
            continue;
        if (const auto cCount = ItemCalls::GetContainerCount(acReference, pItem))
            items.emplace_back(pItem, *cCount);
    }
    return items;
}

ItemCalls::AliasHolds ItemCalls::AliasHold(const ExtraDataList& acList) noexcept
{
    auto* pArray = static_cast<ExtraAliasInstanceArray*>(acList.GetByType(ExtraDataType::AliasInstanceArray));
    if (!pArray)
        return AliasHolds::None;
    constexpr uint32_t cQuestObject = 1 << 2; // FNAM, CommonLibSSE-NG BGSBaseAlias::FLAGS::kQuestObject
    AliasHolds holds = AliasHolds::None;
    const BSReadLockGuard _(pArray->lock);
    for (const void* pEntry : pArray->aliases)
    {
        const auto* pInstance = static_cast<const AliasInstance*>(pEntry);
        const auto* pAlias = pInstance ? static_cast<const BGSBaseAlias*>(pInstance->alias) : nullptr;
        if (!pAlias)
            continue;
        const uint32_t cEvent = pAlias->owningQuest ? pAlias->owningQuest->startEvent : 0;
        if (PartyItems::AliasBrings(pAlias->fillType, pAlias->flags & cQuestObject, cEvent))
            return AliasHolds::Party;
        holds = AliasHolds::DropQuest;
    }
    return holds;
}

std::optional<std::vector<Inventory::EffectItem>> ItemCalls::SessionEffects(const MagicItem& acItem) noexcept
{
    std::vector<Inventory::EffectItem> effects;
    for (const EffectItem* pEffect : acItem.listOfEffects)
    {
        const auto cSetting = pEffect && pEffect->pEffectSetting ? ToSession(pEffect->pEffectSetting->formID) : std::nullopt;
        if (!cSetting)
            return std::nullopt;
        effects.push_back({pEffect->data.fMagnitude, pEffect->data.iArea, pEffect->data.iDuration, pEffect->fRawCost, *cSetting});
    }
    return effects;
}

std::optional<Recipe> ItemCalls::PotionRecipeOf(const TESForm* apForm) noexcept
{
    const auto* pItem = apForm && IsCreatedForm(apForm->formID) ? Cast<AlchemyItem>(const_cast<TESForm*>(apForm)) : nullptr;
    if (!pItem || pItem->IsFood())
        return std::nullopt;
    // An effect's conditions do not travel: such a potion is its game's own.
    for (const EffectItem* pEffect : pItem->listOfEffects)
        if (pEffect && pEffect->Condition.pHead)
            return std::nullopt;
    auto effects = ItemCalls::SessionEffects(*pItem);
    if (!effects || effects->empty())
        return std::nullopt;
    return Recipe{pItem->IsPoison(), std::move(*effects)};
}

EnchantmentItem* ItemCalls::CreateEnchantment(const Inventory::EnchantmentData& aData) noexcept
{
    // BGSCreatedObjectManager::AddWeaponEnchantment / AddArmorEnchantment.
    ENGINE_FUNCTION(s_addWeaponEnchantment, 36165);
    ENGINE_FUNCTION(s_addArmorEnchantment, 36166);

    NewEffects effects;
    if (!effects.Set(aData.Effects))
        return nullptr;
    return (aData.IsWeapon ? s_addWeaponEnchantment.Get() : s_addArmorEnchantment.Get())(BGSCreatedObjectManager::Get(), &effects.Array);
}

AlchemyItem* ItemCalls::MakePotion(const Recipe& acRecipe) noexcept
{
    // BGSCreatedObjectManager::AddPotion / AddPoison: the manager, the made form (a created-object smart pointer), the effects.
    ENGINE_FUNCTION(s_addPotion, 36167);
    ENGINE_FUNCTION(s_addPoison, 36168);

    auto* pManager = BGSCreatedObjectManager::Get();
    NewEffects effects;
    if (!pManager || acRecipe.Effects.empty() || !effects.Set(acRecipe.Effects))
        return nullptr;
    AlchemyItem* pMade = nullptr;
    (acRecipe.IsPoison ? s_addPoison.Get() : s_addPotion.Get())(pManager, &pMade, &effects.Array);
    return pMade;
}

NewEffects::~NewEffects() noexcept
{
    if (Array.data)
        Memory::Free(Array.data);
}

bool NewEffects::Set(const std::vector<Inventory::EffectItem>& acEffects) noexcept
{
    Array.Resize(acEffects.size());
    for (uint32_t i = 0; i < acEffects.size(); ++i)
    {
        const auto& cEffect = acEffects[i];
        EffectItem item{};
        item.data = {cEffect.Magnitude, cEffect.Area, cEffect.Duration};
        item.fRawCost = cEffect.RawCost;
        item.pEffectSetting = Cast<EffectSetting>(TESForm::GetById(ToGame(cEffect.EffectId)));
        if (!item.pEffectSetting)
        {
            spdlog::error("NewEffects: effect {:X}:{:X} not in this game", cEffect.EffectId.ModId, cEffect.EffectId.BaseId);
            return false;
        }
        Array[i] = item;
    }
    return true;
}
