#include <AI/AIProcess.h>
#include <DefaultObjectManager.h>
#include <EquipManager.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraDataList.h>
#include <Forms/TESBoundObject.h>
#include <Forms/TESObjectWEAP.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <adapters/Players/Outfit.h>
#include <adapters/Players/PlayerCopies.h>
#include <adapters/Players/Reference.h>
#include <algorithm>

namespace Coop::Native
{
namespace
{
bool WornType(FormType aType)
{
    return aType == FormType::Armor || aType == FormType::Ammo;
}

bool HeldType(FormType aType)
{
    return aType == FormType::Weapon || aType == FormType::Scroll || aType == FormType::Armor ||
           aType == FormType::Light;
}

TESForm* Item(ItemId aItem, bool aHeld)
{
    if (aItem == ItemId{} || static_cast<uint64_t>(aItem) > UINT32_MAX)
        return nullptr;
    auto* form = TESForm::GetById(static_cast<uint32_t>(aItem));
    if (!form || form->IsTemporary())
        return nullptr;
    return (aHeld ? HeldType(form->formType) : WornType(form->formType)) ? form : nullptr;
}

bool BothSlots(const TESForm* apItem)
{
    if (!apItem || apItem->formType != FormType::Weapon)
        return false;
    ENGINE_FUNCTION(covers, 23605);
    const auto* slot = static_cast<const TESObjectWEAP*>(apItem)->equipSlot;
    const auto& slots = DefaultObjectManager::Get();
    return slot && covers(slot, slots.leftEquipSlot) && covers(slot, slots.rightEquipSlot);
}

// A copy has an empty private base container. Keep one sample of each visible item.
// Never retain a stack pointer across AddObjectToContainer or an equip call.
void PutOn(Actor& aActor, TESForm& aItem, TESForm* apSlot, int aRequired = 1)
{
    ENGINE_FUNCTION(equip, 38894);
    auto* manager = EquipManager::Get();
    if (!manager)
        return;
    const auto* changes = aActor.FindContainerChanges();
    int present = 0;
    if (changes && changes->entries)
        for (const auto* row : *changes->entries)
            if (row && row->form == &aItem && row->count > 0)
                present = row->count;
    if (present < aRequired)
        aActor.AddObjectToContainer(static_cast<TESBoundObject*>(&aItem), nullptr, aRequired - present, nullptr);
    if (!aActor.IsDeleted())
        equip(manager, &aActor, &aItem, nullptr, 1, apSlot, false, true, false, true);
}

void TakeOff(Actor& aActor, TESForm& aItem, TESForm* apSlot)
{
    ENGINE_FUNCTION(unequip, 38901);
    if (auto* manager = EquipManager::Get())
        unequip(manager, &aActor, &aItem, nullptr, 1, apSlot, false, true, false, true, nullptr);
}

void Spell(Actor& aActor, uint32_t aHand, uint32_t aId, bool aSelected)
{
    ENGINE_FUNCTION(select, 38896);
    ENGINE_FUNCTION(clear, 38903);
    auto* spell = TESForm::GetById(aId);
    auto* manager = EquipManager::Get();
    if (!manager || !spell || spell->formType != FormType::Spell || spell->IsTemporary())
        return;
    if (aSelected)
        select(manager, &aActor, spell, aHand);
    else
        clear(manager, &aActor, spell, aHand);
}
} // namespace

std::vector<Garment> Clothing(const Actor& aActor)
{
    std::vector<Garment> worn;
    const auto* changes = aActor.FindContainerChanges();
    if (!changes || !changes->entries)
        return worn;
    for (const auto* row : *changes->entries)
    {
        if (!row || !row->form || row->form->IsTemporary() || !WornType(row->form->formType) || !row->dataList)
            continue;
        for (auto* list : *row->dataList)
            if (list && (list->Contains(ExtraDataType::Worn) || list->Contains(ExtraDataType::WornLeft)))
            {
                worn.push_back({ItemId{row->form->formID}, 1, true});
                break;
            }
    }
    std::ranges::sort(worn, {}, &Garment::item);
    return worn;
}

Hands HeldItems(const Actor& aActor)
{
    Hands hands;
    if (aActor.currentProcess)
        for (uint32_t i = 0; i < 2; ++i)
        {
            const auto* form = aActor.currentProcess->equippedObject[i];
            if (!form || form->IsTemporary())
                continue;
            if (form->formType == FormType::Spell)
                (i ? hands.rightSpell : hands.leftSpell) = form->formID;
            else if (HeldType(form->formType))
                (i ? hands.right : hands.left) = ItemId{form->formID};
        }
    hands.both = hands.left != ItemId{} && hands.left == hands.right && BothSlots(Item(hands.left, true));
    return hands;
}

ActorCondition Condition(const Actor& aActor)
{
    ActorCondition state;
    state.drawn = aActor.actorState.IsWeaponDrawn();
    state.sneaking = aActor.actorState.IsSneaking();
    return state;
}

void PlayerCopies::Dress(const PlaybackActor& aActor, const std::vector<Garment>& aItems)
{
    const auto* entry = Find(aActor.Key());
    if (!entry)
        return;
    const Reference ref(entry->handle, entry->body.identity, entry->key.form);
    auto* actor = ref.Get();
    if (!actor || !actor->currentProcess)
        return;
    const auto worn = Clothing(*actor);
    for (const auto& item : worn)
        if (std::ranges::find(aItems, item) == aItems.end())
            if (auto* base = Item(item.item, false))
                TakeOff(*actor, *base, nullptr);
    for (const auto& item : aItems)
        if (item.worn && std::ranges::find(worn, item) == worn.end())
            if (auto* base = Item(item.item, false))
                PutOn(*actor, *base, nullptr);
}

void PlayerCopies::Equip(const PlaybackActor& aActor, const Hands& aHands)
{
    const auto* entry = Find(aActor.Key());
    if (!entry)
        return;
    const Reference ref(entry->handle, entry->body.identity, entry->key.form);
    auto* actor = ref.Get();
    if (!actor || !actor->currentProcess)
        return;
    if (aHands.both)
    {
        auto* item = Item(aHands.right, true);
        if (BothSlots(item))
            PutOn(*actor, *item, nullptr);
        return;
    }
    const auto& slots = DefaultObjectManager::Get();
    for (uint32_t hand = 0; hand < 2; ++hand)
    {
        const auto seen = HeldItems(*actor);
        const auto before = hand ? seen.right : seen.left;
        const auto after = hand ? aHands.right : aHands.left;
        const auto oldSpell = hand ? seen.rightSpell : seen.leftSpell;
        const auto newSpell = hand ? aHands.rightSpell : aHands.leftSpell;
        if (before == after && oldSpell == newSpell)
            continue;
        auto* slot = hand ? slots.rightEquipSlot : slots.leftEquipSlot;
        if (oldSpell)
            Spell(*actor, hand, oldSpell, false);
        if (auto* item = Item(before, true))
            TakeOff(*actor, *item, slot);
        if (newSpell)
            Spell(*actor, hand, newSpell, true);
        else if (auto* item = Item(after, true))
            PutOn(*actor, *item, slot, aHands.left == aHands.right ? 2 : 1);
    }
}

void PlayerCopies::Restore(const PlaybackActor& aActor, const ActorCondition& aState)
{
    const auto* entry = Find(aActor.Key());
    if (!entry)
        return;
    const Reference ref(entry->handle, entry->body.identity, entry->key.form);
    if (auto* actor = ref.Get())
    {
        actor->actorState.SetSneakingFlag(aState.sneaking);
        if (actor->actorState.IsWeaponDrawn() != aState.drawn)
            actor->ShowWeaponDrawn(aState.drawn);
    }
}
} // namespace Coop::Native
