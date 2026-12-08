#include <ItemCalls.h>
#include <EquipManager.h>
#include <AI/AIProcess.h>
#include <Combat/HitOwnership.h>
#include <core/ItemIds.h>
#include <items/Overrides.h>
#include <core/FormIds.h>
#include <ScopedSet.h>

extern thread_local bool g_forceAnimation;

Inventory ItemCalls::GetActorInventory(const Actor& acActor) noexcept
{
    Inventory inventory = acActor.GetInventory();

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
    Inventory inventory = acActor.GetInventory();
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

    if (!aActor.GetExtension()->IsPlayer() && std::ranges::any_of(currentInventory.Entries, &Inventory::Entry::IsQuestItem))
        aActor.SetInventoryRetainingQuestItems(currentInventory, acInventory);
    else
        aActor.SetInventory(acInventory);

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
    ExtraDataList* pExtraData = aActor.GetExtraDataFromItem(arEntry);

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
