#include <Events/EventDispatcher.h>
#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Functions/Actor.h>
#include <Havok/bhkCollision.h>
#include <Interface/CrosshairPickData.h>
#include <Interface/ItemMenuWatch.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <TES.h>
#include <adapters/Holders/MenuAccess.h>
#include <adapters/Inventory/Aliases.h>
#include <adapters/Inventory/Drops.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Stacks.h>
#include <adapters/Saves/Equipment.h>
#include <adapters/World/Loaded.h>

namespace Coop::Native
{
bool ItemBase(const TESForm* apBase)
{
    if (!apBase || (apBase->IsTemporary() && apBase->formType != FormType::Alchemy))
        return false;
    switch (apBase->formType)
    {
    case FormType::Scroll:
    case FormType::Armor:
    case FormType::Book:
    case FormType::Ingredient:
    case FormType::Misc:
    case FormType::Weapon:
    case FormType::Ammo:
    case FormType::Key:
    case FormType::Alchemy:
    case FormType::SoulGem:
        return true;
    default:
        return false;
    }
}

std::optional<SubjectId> PlacedId(const TESObjectREFR* apObject)
{
    if (!apObject || apObject->formType != FormType::Reference || !apObject->formID || !ItemBase(apObject->baseForm))
        return {};
    if (!apObject->IsTemporary())
        return SubjectId{apObject->formID};
    if (const auto drop = DropSubject(*apObject))
        return drop;
    // A quest-created reference can have a different FF number on each load.
    const auto alias = ReadAlias(apObject->extraData);
    return alias && *alias != SubjectId{} ? alias : std::nullopt;
}

std::optional<LooseItem> DeletedPlacement(const TESForm& aForm)
{
    if (aForm.formType != FormType::Reference || aForm.IsTemporary() || !aForm.IsDeleted())
        return {};
    const auto& object = static_cast<const TESObjectREFR&>(aForm);
    const auto id = PlacedId(&object);
    if (!id)
        return {};
    return LooseItem{.object = *id, .item = StackKey{ItemId{object.baseForm->formID}}};
}

TESObjectREFR* ResolvePlacedItem(SubjectId aId)
{
    const auto questId = static_cast<uint32_t>(static_cast<uint64_t>(aId) >> 32);
    const auto local = static_cast<uint32_t>(aId);
    if (!questId)
    {
        if (!local || local >= 0xff000000)
            return nullptr;
        auto* object = Cast<TESObjectREFR>(TESForm::GetById(local));
        return PlacedId(object) == aId ? object : nullptr;
    }
    if (questId >= 0xff000000)
        return ResolveDrop(aId);
    auto* quest = Cast<TESQuest>(TESForm::GetById(questId));
    if (!quest || quest->IsDeleted() || !quest->GetRefAlias(local))
        return nullptr;
    if (auto* object = quest->GetAliasedRef(local); PlacedId(object) == aId)
        return object;
    auto* object = BoundItem(aId);
    return PlacedId(object) == aId ? object : nullptr;
}

namespace
{
bool Present(const TESObjectREFR& aObject)
{
    return !aObject.IsDisabled() && !aObject.IsDeleted() && (!aObject.IsTemporary() || aObject.parentCell);
}

std::optional<SubjectId> FromHandle(uint32_t aHandle)
{
    const auto id = TESObjectREFR::FormIdByHandle(aHandle);
    return id ? PlacedId(Cast<TESObjectREFR>(TESForm::GetById(id))) : std::nullopt;
}

std::optional<SubjectId> Held()
{
    const auto* player = PlayerCharacter::Get();
    if (player && player->grabMode && player->grabbedObject)
        return FromHandle(player->grabbedObject);
    return {};
}
} // namespace

std::optional<SubjectId> Target()
{
    const auto* pick = CrosshairPickData::Get();
    if (!pick || !pick->targetHandle)
        return {};
    return FromHandle(pick->targetHandle);
}

void PlacedItems::HoldAttempted()
{
    if (const auto* player = PlayerCharacter::Get(); player && player->grabMode == 1 && player->grabbedObject)
        ++m_press;
}

std::optional<NativeGrip> PlacedItems::Hand()
{
    // Telekinesis also holds the reference. It blocks pickup, but ReleaseGrab must not end the spell.
    const auto* player = PlayerCharacter::Get();
    if (!player || player->grabMode != 1)
        return {};
    const auto press = m_press.load();
    const auto hand = Held();
    if (!hand || !ResolvePlacedItem(*hand) || m_press.load() != press)
        return {};
    return NativeGrip{*hand, press};
}

namespace
{
// This pickup path covers one rigid body. Never move just one part of a compound reference.
bhkNiCollisionObject* SingleBody(TESObjectREFR* apObject)
{
    auto* node = apObject && !apObject->IsDeleted() ? apObject->GetNiNode() : nullptr;
    if (!node)
        return nullptr;
    const auto collisions = CollisionObjectsOf(*node);
    if (collisions.size() != 1 || !collisions.front()->body->referencedObject)
        return nullptr;
    return collisions.front();
}
} // namespace

std::optional<Pose> PlacedItems::Position(SubjectId aObject)
{
    const auto* collision = SingleBody(ResolvePlacedItem(aObject));
    if (!collision)
        return {};
    const auto* body = collision->body->referencedObject;
    auto* world = WorldOf(*body);
    if (!world)
        return {};
    const BSReadLockGuard guard(world->worldLock);
    const auto& p = body->translation;
    const auto& r = body->rotations[1];
    const auto q = glm::normalize(glm::quat(r[3], r[0], r[1], r[2]));
    return Pose{aObject, {}, 0, p[0] * cHavokToGame, p[1] * cHavokToGame, p[2] * cHavokToGame, {q.x, q.y, q.z, q.w}};
}

BodyAccess PlacedItems::Place(const Pose& aPose, bool aHeld)
{
    const auto id = aPose.object;
    if (Held() == id)
        return BodyAccess::Busy;
    if (!aHeld && !Free(id))
        return BodyAccess::Busy;
    auto* object = ResolvePlacedItem(id);
    if (!object)
        return BodyAccess::Unloaded;
    if (!Present(*object))
    {
        Free(id);
        return BodyAccess::Absent;
    }
    auto* collision = SingleBody(object);
    if (!collision)
        return object->GetNiNode() ? BodyAccess::Absent : BodyAccess::Unloaded;
    const auto* body = collision->body->referencedObject;
    if (!WorldOf(*body))
        return BodyAccess::Busy;
    if (!body->IsDynamic())
        return BodyAccess::Absent;

    // A temporary keyframe can survive in Skyrim's save (19537/19538).
    // Keep the real motion type. Physics supports an unchanged hold between packets.
    const auto& q = aPose.rotation;
    if (!PlaceBody(*collision->body, {aPose.x, aPose.y, aPose.z}, glm::normalize(glm::quat(q.w, q.x, q.y, q.z)), {}, {},
                   true))
        return BodyAccess::Busy;
    if (aHeld)
        m_supported[id] = reinterpret_cast<uintptr_t>(body);
    FollowBody(*collision);
    return BodyAccess::Placed;
}

bool PlacedItems::Free(SubjectId aObject)
{
    const auto held = m_supported.find(aObject);
    if (held == m_supported.end())
        return true;
    if (auto* collision = SingleBody(ResolvePlacedItem(aObject)))
    {
        const auto* body = collision->body->referencedObject;
        if (reinterpret_cast<uintptr_t>(body) == held->second && body->IsDynamic() && WorldOf(*body) &&
            !SteerBody(*collision->body, {}, {}))
            return false;
    }
    m_supported.erase(held);
    return true;
}

void PlacedItems::Grabbed(SubjectId aObject)
{
    auto* object = ResolvePlacedItem(aObject);
    auto* events = EventDispatcherManager::Get();
    if (!object || !events)
        return;
    const TESGrabReleaseEvent event{object, true};
    events->grabReleaseEvent.PushEvent(&event);
}

bool PlacedItems::FreeAll(bool aWorldReplaced)
{
    if (aWorldReplaced)
        m_supported.clear();
    for (auto it = m_supported.begin(); it != m_supported.end();)
    {
        const auto id = it->first;
        ++it;
        Free(id);
    }
    if (!m_supported.empty())
        return false;
    ForgetDrops();
    return true;
}

void PlacedItems::ReleaseGrip(NativeGrip aGrip)
{
    auto* player = PlayerCharacter::Get();
    if (!player || Hand() != aGrip || player->grabMode != 1 || m_press.load() != aGrip.press)
        return;
    ENGINE_FUNCTION(releaseGrab, 40553);
    releaseGrab(player);
}

bool PlacedItems::WouldSteal(SubjectId aObject) const
{
    const auto* object = ResolvePlacedItem(aObject);
    const auto* player = PlayerCharacter::Get();
    // The host's alarm names the same owner (40533).
    return object && player && Present(*object) && object->ResolvedOwner() && !object->IsAnOwner(player, true, false);
}

LocalObject PlacedItems::Observe(SubjectId aObject)
{
    return InspectPlaced(aObject);
}

LocalObject InspectPlaced(SubjectId aObject)
{
    LocalObject seen{Held()};
    if (auto* object = ResolvePlacedItem(aObject))
    {
        seen.inWorld = Present(*object);
        seen.deleted = object->IsDeleted();
        seen.removed = seen.deleted || object->IsDisabled();
        if (*seen.inWorld)
        {
            auto* list = object->GetExtraDataList();
            seen.leveled = list && list->Contains(ExtraDataType::LeveledItemBase);
            seen.stack = Stack(*object->baseForm, list);
            seen.blocked = object->BlocksActivation();
        }
    }
    else
        seen.removed = DropCollected(aObject);
    return seen;
}

bool PlacedItems::Dress(const Quantity& aCarried)
{
    const auto item = aCarried.item.base;
    const auto* form = item != ItemId{} && item < ItemId{0xff000000} ? TESForm::GetById(static_cast<uint32_t>(item))
                                                                     : nullptr;
    if (!form || form->formType != FormType::Armor || form->IsDeleted() || aCarried.item.RequiresActorState())
        return true;
    Quantity worn{aCarried.item, 1};
    worn.item.worn = true;
    // The save adapter already resolves the exact current list and calls 38894 without forcing it.
    return EquipStack(aCarried, worn) != EquipmentAccess::Busy;
}

ItemInfo ReadItem(ItemId aBase, ItemNames aNames)
{
    if (aBase == ItemId{} || aBase >= ItemId{0xff000000})
        return {};
    const auto* form = TESForm::GetById(static_cast<uint32_t>(aBase));
    if (!form)
        return {};
    const bool key = form->formType == FormType::Key;
    const auto* name = aNames == ItemNames::All || (key && aNames == ItemNames::Keys) ? form->GetName() : nullptr;
    return {key, name ? name : ""};
}

ItemInfo PlacedItems::DescribeItem(ItemId aBase, ItemNames aNames)
{
    return ReadItem(aBase, aNames);
}

std::optional<LooseItem> PlacedItems::InspectLoose(SubjectId aObject)
{
    const auto seen = Observe(aObject);
    if (!seen.stack)
        return {};
    return LooseItem{.object = aObject, .item = seen.stack->item, .present = true, .count = seen.stack->count};
}

bool PlacedItems::LeveledPlacement(const TESForm* apForm)
{
    auto* ref = apForm && apForm->formType == FormType::Reference
                    ? static_cast<TESObjectREFR*>(const_cast<TESForm*>(apForm)) // NOLINT(cppcoreguidelines-pro-type-const-cast): a read; 11810-style getters are not const
                    : nullptr;
    const auto* list = ref ? ref->GetExtraDataList() : nullptr;
    return list && list->Contains(ExtraDataType::LeveledItemBase);
}

void PlacedItems::MatchRoll(SubjectId aObject, ItemId aPrevious, ItemId aBase)
{
    if (aBase == ItemId{} || aBase >= ItemId{0xff000000} || Held() == aObject)
        return;
    auto* base = TESForm::GetById(static_cast<uint32_t>(aBase));
    auto* object = ResolvePlacedItem(aObject);
    if (!object || !Present(*object) || ItemId{object->baseForm->formID} != aPrevious || !ItemBase(base))
        return;
    auto* list = object->GetExtraDataList();
    const auto stack = Stack(*object->baseForm, list);
    if (!list || !list->Contains(ExtraDataType::LeveledItemBase) || !stack || stack->item.HasBinding())
        return;
    // PickLeveledBase 20232 installs the base and marks CHANGE_REFR_BASEOBJECT. Replace the old model too.
    object->SetBaseForm(base);
    if (auto* current = ResolvePlacedItem(aObject); current && ItemId{current->baseForm->formID} == aBase)
    {
        current->MarkChanged(TESObjectREFR::CHANGE_REFR_BASEOBJECT);
        if (current->GetNiNode() && Present(*current))
            current->Reload3D();
    }
}

void PlacedItems::RemoveFromWorld(SubjectId aObject)
{
    auto* object = ResolvePlacedItem(aObject);
    if (!object || !Present(*object) || Held() == aObject)
        return;
    const auto stack = Stack(*object->baseForm, object->GetExtraDataList());
    if (!stack || stack->item.HasBinding())
        return;
    object->DisableImpl();
    if (auto* current = ResolvePlacedItem(aObject);
        current && !current->IsDeleted() && Stack(*current->baseForm, current->GetExtraDataList()) == stack)
        current->SetDelete(true);
}

std::optional<Bag> PlacedItems::ReadStacks(ItemId aBase)
{
    // Whole-bag reads wait for all menus. A watched menu can refresh individual rows.
    if (!InWorld() || (aBase == ItemId{} ? ReadingItems() : !CanEditPlayerBag()))
        return {};
    return ReadBag(aBase);
}

std::optional<int32_t> PlacedItems::CountStack(const StackKey& aItem)
{
    const auto bag = ReadStacks(aItem.base);
    if (!bag)
        return {};
    const auto found = bag->find(aItem);
    return found == bag->end() ? 0 : found->second;
}

bool PlacedItems::PickUp(SubjectId aObject, const Quantity& aStack, int32_t aObserved, bool aBought)
{
    if (!CanCollect(OpenItemMenu(), aBought))
        return false;
    auto* player = PlayerCharacter::Get();
    // An open shop lists this bag. Its UI pass finishes first and the list is rebuilt after (51031).
    const ItemMenuWatch::Change listed(player);
    if (CountStack(aStack.item) != aObserved || Held() == aObject)
        return false;
    auto* object = ResolvePlacedItem(aObject);
    // 40533 adds even a deleted item. Do the last check at the call and retain no pointers past it.
    if (!player || !object || !Present(*object))
        return false;
    auto stack = Stack(*object->baseForm, object->GetExtraDataList());
    if (aBought && stack)
        stack->item.owner = {};
    if (stack != aStack)
        return false;
    // As 13771 does. 40533 then finds no theft and drops the owner from the item.
    if (aBought)
        object->SetOwner(player->baseForm);
    m_original(*player, *object, aStack.count);
    return true;
}

int32_t PlacedItems::Adjust(const StackKey& aItem, int32_t aObserved, int32_t aDelta)
{
    if (!aDelta || !CanEditPlayerBag())
        return 0;
    const ItemMenuWatch::Change listed(PlayerCharacter::Get());
    return CountStack(aItem) == aObserved ? ChangeStack(aItem, aDelta) : 0;
}
} // namespace Coop::Native
