#include <AI/AIProcess.h>
#include <Components/TESContainer.h>
#include <DefaultObjectManager.h>
#include <EquipManager.h>
#include <ExtraData/ExtraContainerChanges.h>
#include <ExtraData/ExtraDataList.h>
#include <Forms/TESBoundObject.h>
#include <Forms/TESNPC.h>
#include <Forms/TESObjectWEAP.h>
#include <Forms/TESPackage.h>
#include <Forms/TESQuest.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <Havok/Ragdoll.h>
#include <RTTI.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Outfit.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Inventory/Stacks.h>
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

} // namespace

bool BothSlots(const TESForm* apItem)
{
    if (!apItem || apItem->formType != FormType::Weapon)
        return false;
    ENGINE_FUNCTION(covers, 23605);
    const auto* slot = static_cast<const TESObjectWEAP*>(apItem)->equipSlot;
    const auto& slots = DefaultObjectManager::Get();
    return slot && covers(slot, slots.leftEquipSlot) && covers(slot, slots.rightEquipSlot);
}

namespace
{
// An adopted NPC may already carry the item in its base container.
// Never retain a stack pointer across AddObjectToContainer or an equip call.
void PutOn(Actor& aActor, TESForm& aItem, TESForm* apSlot, int aRequired = 1)
{
    ENGINE_FUNCTION(equip, 38894);
    auto* manager = EquipManager::Get();
    if (!manager)
        return;
    const auto* changes = aActor.FindContainerChanges();
    auto* container = aActor.GetContainer();
    int64_t present = container ? container->GetItemCount(&aItem) : 0;
    if (changes && changes->entries)
        for (const auto* row : *changes->entries)
            if (row && row->form == &aItem)
                present += row->count;
    if (present < aRequired)
        aActor.AddObjectToContainer(static_cast<TESBoundObject*>(&aItem), nullptr,
                                    static_cast<int32_t>(aRequired - std::max<int64_t>(0, present)), nullptr);
    if (!aActor.IsDeleted())
        equip(manager, &aActor, &aItem, nullptr, 1, apSlot, false, true, false, true);
}

void TakeOff(Actor& aActor, TESForm& aItem, TESForm* apSlot)
{
    ENGINE_FUNCTION(unequip, 38901);
    if (auto* manager = EquipManager::Get())
        unequip(manager, &aActor, &aItem, nullptr, 1, apSlot, false, true, false, true, nullptr);
}

std::map<ItemId, int32_t> CarriedItems(const Actor& aActor)
{
    std::map<ItemId, int32_t> carried;
    const auto* changes = aActor.FindContainerChanges();
    if (!changes || !changes->entries)
        return carried;
    for (const auto* row : *changes->entries)
    {
        if (!row || !row->form || row->form->IsTemporary() || row->count <= 0)
            continue;
        if (!WornType(row->form->formType) && !HeldType(row->form->formType))
            continue;
        carried[ItemId{row->form->formID}] += row->count;
    }
    return carried;
}

void TrimCarried(CopyKind aKind, Actor& aActor, ActorCopies::ChooseDrops aChooseDrops)
{
    if (!aChooseDrops || aKind != CopyKind::Player || aActor.IsDeleted())
        return;
    const auto drops = aChooseDrops(aKind, CarriedItems(aActor), Clothing(aActor), HeldItems(aActor));
    for (const auto& drop : drops)
        if (!aActor.IsDeleted())
            if (auto* form = TESForm::GetById(static_cast<uint32_t>(drop.item));
                form && !form->IsTemporary() && (WornType(form->formType) || HeldType(form->formType)))
                aActor.RemoveItem(static_cast<TESBoundObject*>(form), drop.count, ITEM_REMOVE_REASON::kRemove, nullptr,
                                  nullptr);
}

bool MarkedWorn(const Actor& aActor, TESForm& aItem, bool aLeft)
{
    const auto* changes = aActor.FindContainerChanges();
    if (changes && changes->entries)
        for (const auto* row : *changes->entries)
            if (row && row->form == &aItem && row->dataList)
                for (auto* list : *row->dataList)
                    if (list && list->Contains(aLeft ? ExtraDataType::WornLeft : ExtraDataType::Worn))
                        return true;
    return false;
}

bool Voice(const TESForm* apForm)
{
    return apForm && !apForm->IsTemporary() && !apForm->IsDeleted() && !apForm->IsStillLoading() &&
           (apForm->formType == FormType::Shout || apForm->formType == FormType::Spell);
}

void SelectVoice(Actor& aActor, uint32_t aVoice)
{
    auto* manager = EquipManager::Get();
    auto* before = aActor.equippedShout;
    if (!manager || (before ? before->formID : 0) == aVoice)
        return;
    ENGINE_FUNCTION(equipVoice, 38897);
    ENGINE_FUNCTION(clearVoice, 38904);
    if (!aVoice)
    {
        if (Voice(before))
            clearVoice(manager, &aActor, before);
    }
    else if (auto* after = TESForm::GetById(aVoice); Voice(after))
        equipVoice(manager, &aActor, after);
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
    if (Voice(aActor.equippedShout))
        hands.voice = aActor.equippedShout->formID;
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

namespace
{
ActorPool ReadPool(const Actor& aActor, Vital aPool)
{
    const auto id = static_cast<uint32_t>(aPool);
    return {aActor.GetActorPermanentValue(id), aActor.GetActorTemporaryValue(id), aActor.GetActorValue(id)};
}

void WritePool(Actor& aActor, const PoolWrite& aWrite)
{
    using Mode = ActorValueOwner::ForceMode;
    const auto id = static_cast<uint32_t>(aWrite.pool);
    switch (aWrite.part)
    {
    case PoolPart::Permanent:
        aActor.ForceActorValue(Mode::PERMANENT, id, aWrite.value);
        break;
    case PoolPart::Temporary: {
        // ForceActorValue takes a target current value for this mode. Re-read after the permanent write.
        const float delta = aWrite.value - aActor.GetActorTemporaryValue(id);
        if (delta != 0)
            aActor.ForceActorValue(Mode::TEMPORARY, id, aActor.GetActorValue(id) + delta);
        break;
    }
    case PoolPart::Current:
        aActor.ForceActorValue(Mode::DAMAGE, id, aWrite.value);
        break;
    }
}
} // namespace

ActorCondition Condition(Actor& aActor)
{
    ActorCondition state;
    state.level = aActor.GetLevel();
    ENGINE_FUNCTION(currentScene, 37247);
    if (const auto* scene = currentScene(&aActor); scene && !scene->IsTemporary())
        state.scene = scene->formID;
    if (const auto* package = aActor.GetCurrentPackage(); package && !package->IsTemporary())
        state.package = package->formID;
    if (aActor.GetNiNode() && !aActor.IsDead())
    {
        const auto layer = aActor.BodiesLayer();
        if (layer == 8 || layer == 33)
            state.biped.layer = layer;
        if (aActor.actorState.GetSitSleepState() && !aActor.GetRiddenMount())
        {
            state.seated = true;
            if (const auto* seat = aActor.GetSeatFurniture())
                state.furniture.form = seat->formID;
        }
        // 39912 restores graph physics at exit. Also observe a standing biped kept in the world.
        if (state.seated || state.biped.layer)
            state.biped.graphsStep = GraphsStepPhysics(aActor).value_or(true);
    }
    state.health = ReadPool(aActor, Vital::Health);
    state.magicka = ReadPool(aActor, Vital::Magicka);
    state.stamina = ReadPool(aActor, Vital::Stamina);
    state.alpha =
        aActor.currentProcess && aActor.currentProcess->middleProcess ? aActor.currentProcess->GetAlpha() : 1.f;
    state.dead = aActor.IsDead();
    state.raised = ActorState::LifeStateOf(aActor.actorState.flags1) == ActorState::kLifeReanimated;
    state.drawn = aActor.actorState.IsWeaponDrawn();
    state.sneaking = aActor.actorState.IsSneaking();
    state.blocking = (aActor.actorState.flags2 & 0x100u) != 0;
    if (aActor.actorState.IsBleedingOut())
        state.down = ActorState::LifeStateOf(aActor.actorState.flags1);
    if (aActor.IsMount())
    {
        const auto* owner = aActor.GetOwner();
        if (!owner)
            state.mountOwner = 0;
        else if (!owner->IsTemporary() && (owner->formType == FormType::Faction || owner->formType == FormType::Npc))
            state.mountOwner = owner->formID;
    }
    return state;
}

void ActorCopies::Dress(const PlaybackActor& aActor, const std::vector<Garment>& aItems)
{
    auto* entry = Find(aActor.Key());
    if (!entry)
        return;
    const auto kind = entry->kind;
    const auto ref = entry->Resolve();
    auto* actor = ref.Get();
    if (!actor || !actor->currentProcess)
        return;
    if (ReadingItems())
    {
        entry->waitingForMenu = true;
        return;
    }
    const auto worn = Clothing(*actor);
    for (const auto& item : worn)
        if (std::ranges::find(aItems, item) == aItems.end())
            if (auto* base = Item(item.item, false))
                TakeOff(*actor, *base, nullptr);
    for (const auto& item : aItems)
        if (item.worn && std::ranges::find(worn, item) == worn.end())
            if (auto* base = Item(item.item, false))
                PutOn(*actor, *base, nullptr);
    TrimCarried(kind, *actor, m_chooseDrops);
}

void ActorCopies::Equip(const PlaybackActor& aActor, const Hands& aHands)
{
    auto* entry = Find(aActor.Key());
    if (!entry)
        return;
    const auto kind = entry->kind;
    const auto ref = entry->Resolve();
    auto* actor = ref.Get();
    if (!actor || !actor->currentProcess)
        return;
    if (ReadingItems())
    {
        entry->waitingForMenu = true;
        return;
    }
    SelectVoice(*actor, aHands.voice);
    auto* right = Item(aHands.right, true);
    const bool twoHander = BothSlots(right);
    if (aHands.both)
    {
        const auto seen = HeldItems(*actor);
        if (twoHander && (!seen.both || seen.right != aHands.right) && aHands.left == aHands.right)
        {
            // 38894 can ignore an already worn bow even though 24736 restored only the right hand.
            auto* slot = static_cast<TESObjectWEAP*>(right)->equipSlot;
            if (MarkedWorn(*actor, *right, false))
                TakeOff(*actor, *right, slot);
            PutOn(*actor, *right, slot);
        }
        TrimCarried(kind, *actor, m_chooseDrops);
        return;
    }
    const auto& slots = DefaultObjectManager::Get();
    for (uint32_t i = 0; i < 2; ++i)
    {
        // A torch in the left hand must be the last write if the bow briefly fills both.
        const auto hand = twoHander ? 1 - i : i;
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
        {
            if (item->formType != FormType::Light && MarkedWorn(*actor, *item, !hand))
                TakeOff(*actor, *item, slot);
            PutOn(*actor, *item, item->formType == FormType::Light ? nullptr : slot,
                  aHands.left == aHands.right ? 2 : 1);
        }
    }
    TrimCarried(kind, *actor, m_chooseDrops);
}

void ActorCopies::Revive(const PlaybackActor& aActor, bool aRaised)
{
    auto* entry = Find(aActor.Key());
    if (!entry || entry->kind == CopyKind::Player)
        return;
    const auto ref = entry->Resolve();
    auto* actor = ref.Get();
    if (!actor)
        return;
    if (aRaised)
    {
        // 37490 and the get-up bit from 38820. Resurrect would reset the playing graph.
        actor->Reanimate();
        actor->flags2 |= Actor::ActorFlags::SHOULD_ANIM_GRAPH_UPDATE;
        return;
    }
    if (!actor->IsDead())
        return;
    actor->Resurrect(false);
    if (!actor->IsDead())
        actor->flags2 |= Actor::ActorFlags::SHOULD_ANIM_GRAPH_UPDATE | Actor::ActorFlags::CAN_SPEAK;
    // A dying actor can refuse 37321. Wake the build on the final life transition.
    if (auto* current = Find(aActor.Key()))
        current->awaitingDeath = ActorState::LifeStateOf(actor->actorState.flags1) == ActorState::kLifeDying;
}

void ActorCopies::Restore(const PlaybackActor& aActor, const ActorCondition& aState,
                          std::span<const PoolWrite> aWrites, std::optional<bool> aDraw)
{
    auto* entry = Find(aActor.Key());
    if (!entry)
        return;
    const auto ref = entry->Resolve();
    if (auto* actor = ref.Get())
    {
        if (!aState.dead && actor->IsDead())
            return;
        if (entry->kind != CopyKind::Player && actor->IsMount() && aState.mountOwner && *aState.mountOwner < 0xff000000)
        {
            const auto id = *aState.mountOwner;
            auto* owner = id ? TESForm::GetById(id) : nullptr;
            if ((!id || (owner && (owner->formType == FormType::Faction || owner->formType == FormType::Npc))) &&
                actor->GetOwner() != owner)
                actor->SetOwner(owner);
        }
        auto* scene = aState.scene ? Cast<BGSScene>(TESForm::GetById(aState.scene)) : nullptr;
        auto* package = aState.package ? Cast<TESPackage>(TESForm::GetById(aState.package)) : nullptr;
        if (entry->body.scene != scene || entry->body.package != package)
        {
            entry->body.scene = scene;
            entry->body.package = package;
            Publish();
        }
        if (aState.level && aState.level <= UINT16_MAX && entry->body.level != aState.level)
        {
            entry->body.level = static_cast<uint16_t>(aState.level);
            // Some native checks read the base directly, bypassing Actor::GetLevel.
            if (entry->kind == CopyKind::Player && actor->baseForm && actor->baseForm == entry->base &&
                entry->base->IsTemporary())
            {
                auto& data = static_cast<TESNPC*>(actor->baseForm)->actorData;
                data.flags &= ~TESActorBaseData::PC_LEVEL_MULT;
                data.level = entry->body.level;
            }
            Publish();
        }
        if (auto* process = actor->currentProcess;
            process && process->middleProcess && process->GetAlpha() != aState.alpha)
        {
            process->SetAlpha(aState.alpha);
            actor->UpdateAlpha();
        }
        for (const auto& write : aWrites)
            WritePool(*actor, write);
        entry->RestoreState(*actor, aState);
        if (aDraw && !actor->IsDeleted() && !actor->IsDead())
            actor->ShowWeaponDrawn(*aDraw);
    }
}
} // namespace Coop::Native
