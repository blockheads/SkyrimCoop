#include <Forms/TESObjectCELL.h>
#include <Forms/TESQuest.h>
#include <Functions/Actor.h>
#include <Havok/bhkCollision.h>
#include <Interface/CrosshairPickData.h>
#include <Interface/ItemMenuWatch.h>
#include <NetImmerse/NiNode.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <RuntimeVersion.h>
#include <TES.h>
#include <adapters/Holders/MenuAccess.h>
#include <adapters/Inventory/Aliases.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/Inventory/Stacks.h>

namespace Coop::Native
{
bool InWorld()
{
    auto* player = PlayerCharacter::Get();
    return player && player->parentCell && player->parentCell->formID && player->GetNiNode();
}

std::string LoadOrder()
{
    auto* manager = ModManager::Get();
    if (!manager)
        return {};
    std::string order;
    for (const auto* mod : manager->mods)
        if (mod && mod->IsLoaded())
            order += std::format("{}:{}:{}\n", mod->IsLite(), mod->GetId(), mod->filename);
    if (!order.empty())
        order += SkyrimRuntime::Name;
    return order;
}

bool ItemBase(const TESForm* apBase)
{
    if (!apBase || apBase->IsTemporary())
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
    // A quest-created reference can have a different FF number on each load. Other drops are not placed items.
    const auto alias = ReadAlias(apObject->extraData);
    return alias && *alias != SubjectId{} ? alias : std::nullopt;
}

namespace
{
TESObjectREFR* Resolve(SubjectId aId)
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
        return nullptr;
    auto* quest = Cast<TESQuest>(TESForm::GetById(questId));
    if (!quest || quest->IsDeleted() || !quest->GetRefAlias(local))
        return nullptr;
    auto* object = quest->GetAliasedRef(local);
    return PlacedId(object) == aId ? object : nullptr;
}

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
    if (!hand || !Resolve(*hand) || m_press.load() != press)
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
    const auto* collision = SingleBody(Resolve(aObject));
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
    auto* object = Resolve(id);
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
    const auto identity = reinterpret_cast<uintptr_t>(body);
    if (!WorldOf(*body))
        return BodyAccess::Busy;
    if (body->IsDynamic())
    {
        if (aHeld)
            m_pinned[id] = {identity, body->motionType};
    }
    else if (!m_pinned.contains(id) || m_pinned.at(id).identity != identity ||
             body->motionType != hkpRigidBody::kKeyframed)
        return BodyAccess::Absent;

    // The holder supplies the transform. A stationary remote cup needs support between packets too.
    const auto& q = aPose.rotation;
    if (!PlaceBody(*collision->body, {aPose.x, aPose.y, aPose.z}, glm::normalize(glm::quat(q.w, q.x, q.y, q.z)), {}, {},
                   !aHeld))
        return BodyAccess::Busy;
    FollowBody(*collision);
    return BodyAccess::Placed;
}

bool PlacedItems::Free(SubjectId aObject)
{
    const auto pinned = m_pinned.find(aObject);
    if (pinned == m_pinned.end())
        return true;
    if (auto* collision = SingleBody(Resolve(aObject)))
    {
        const auto* body = collision->body->referencedObject;
        const auto& saved = pinned->second;
        if (reinterpret_cast<uintptr_t>(body) == saved.identity && body->motionType == hkpRigidBody::kKeyframed &&
            WorldOf(*body) && !FreeBody(*collision, static_cast<hkpRigidBody::MotionType>(saved.type)))
            return false;
    }
    m_pinned.erase(pinned);
    return true;
}

bool PlacedItems::FreeAll(bool aWorldReplaced)
{
    if (aWorldReplaced)
        m_pinned.clear();
    for (auto it = m_pinned.begin(); it != m_pinned.end();)
    {
        const auto id = it->first;
        ++it;
        Free(id);
    }
    return m_pinned.empty();
}

void PlacedItems::ReleaseGrip(NativeGrip aGrip)
{
    auto* player = PlayerCharacter::Get();
    if (!player || Hand() != aGrip || player->grabMode != 1 || m_press.load() != aGrip.press)
        return;
    ENGINE_FUNCTION(releaseGrab, 40553);
    releaseGrab(player);
}

LocalObject PlacedItems::Observe(SubjectId aObject)
{
    return InspectPlaced(aObject);
}

LocalObject InspectPlaced(SubjectId aObject)
{
    LocalObject seen{Held()};
    if (auto* object = Resolve(aObject))
    {
        seen.inWorld = Present(*object);
        if (*seen.inWorld)
        {
            auto* list = object->GetExtraDataList();
            seen.leveled = list && list->Contains(ExtraDataType::LeveledItemBase);
            seen.stack = Stack(*object->baseForm, list);
        }
    }
    return seen;
}

bool PlacedItems::IsKey(ItemId aBase)
{
    if (aBase == ItemId{} || aBase >= ItemId{0xff000000})
        return false;
    const auto* form = TESForm::GetById(static_cast<uint32_t>(aBase));
    return form && form->formType == FormType::Key;
}

std::optional<LooseItem> PlacedItems::InspectLoose(SubjectId aObject)
{
    const auto seen = Observe(aObject);
    if (!seen.stack)
        return {};
    return LooseItem{.object = aObject, .item = seen.stack->item, .present = true, .count = seen.stack->count};
}

void PlacedItems::MatchRoll(SubjectId aObject, ItemId aPrevious, ItemId aBase)
{
    if (aBase == ItemId{} || aBase >= ItemId{0xff000000} || Held() == aObject)
        return;
    auto* base = TESForm::GetById(static_cast<uint32_t>(aBase));
    auto* object = Resolve(aObject);
    if (!object || !Present(*object) || ItemId{object->baseForm->formID} != aPrevious || !ItemBase(base))
        return;
    auto* list = object->GetExtraDataList();
    const auto stack = Stack(*object->baseForm, list);
    if (!list || !list->Contains(ExtraDataType::LeveledItemBase) || !stack || stack->item.HasBinding())
        return;
    // PickLeveledBase 20232 installs the base and marks CHANGE_REFR_BASEOBJECT. Replace the old model too.
    object->SetBaseForm(base);
    if (auto* current = Resolve(aObject); current && ItemId{current->baseForm->formID} == aBase)
    {
        current->MarkChanged(TESObjectREFR::CHANGE_REFR_BASEOBJECT);
        if (current->GetNiNode() && Present(*current))
            current->Reload3D();
    }
}

void PlacedItems::RemoveFromWorld(SubjectId aObject)
{
    auto* object = Resolve(aObject);
    if (!object || !Present(*object) || Held() == aObject)
        return;
    const auto stack = Stack(*object->baseForm, object->GetExtraDataList());
    if (!stack || stack->item.HasBinding())
        return;
    object->DisableImpl();
    if (auto* current = Resolve(aObject); current && !current->IsDeleted())
        if (Stack(*current->baseForm, current->GetExtraDataList()) == stack)
            current->SetDelete(true);
}

std::optional<Bag> PlacedItems::ReadStacks(ItemId aBase)
{
    // Whole-bag reads are save/admission boundaries. Only a watched menu can refresh individual rows.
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

bool PlacedItems::PickUp(SubjectId aObject, const Quantity& aStack, int32_t aObserved)
{
    if (ReadingItems() || CountStack(aStack.item) != aObserved || Held() == aObject)
        return false;
    auto* player = PlayerCharacter::Get();
    auto* object = Resolve(aObject);
    // 40533 adds even a deleted item. Do the last check at the call and retain no pointers past it.
    if (!player || !object || !Present(*object) || Stack(*object->baseForm, object->GetExtraDataList()) != aStack)
        return false;
    m_original(*player, *object, aStack.count);
    return true;
}

void PlacedItems::Adjust(const StackKey& aItem, int32_t aObserved, int32_t aDelta)
{
    if (!aDelta || !CanEditPlayerBag())
        return;
    const ItemMenuWatch::Change listed(PlayerCharacter::Get());
    if (CountStack(aItem) == aObserved)
        ChangeStack(aItem, aDelta);
}
} // namespace Coop::Native
