#include <Components/BGSDestructibleObjectForm.h>
#include <ExtraData/ExtraFlags.h>
#include <ExtraData/ExtraObjectHealth.h>
#include <ExtraData/ExtraTeleport.h>
#include <Forms/TESBoundObject.h>
#include <Forms/TESObjectCELL.h>
#include <Functions/Forms.h>
#include <Functions/References.h>
#include <SaveLoad.h>
#include <ScopedSet.h>
#include <TES.h>
#include <VersionDb.h>
#include <adapters/Inventory/PlacedItems.h>
#include <adapters/World/WorldRefs.h>
#include <chrono>
#include <spdlog/spdlog.h>

namespace Coop::Native
{
namespace
{
WorldQueries s_queries{};

PhysicalBase BaseType(FormType aType)
{
    switch (aType)
    {
    case FormType::Activator:
        return PhysicalBase::Activator;
    case FormType::Door:
        return PhysicalBase::Door;
    case FormType::Container:
        return PhysicalBase::Container;
    case FormType::MovableStatic:
        return PhysicalBase::MovableStatic;
    case FormType::Static:
        return PhysicalBase::Static;
    case FormType::Furniture:
        return PhysicalBase::Furniture;
    case FormType::Tree:
        return PhysicalBase::Tree;
    case FormType::Flora:
        return PhysicalBase::Flora;
    case FormType::LeveledItem:
        return PhysicalBase::LeveledItem;
    default:
        return PhysicalBase::Other;
    }
}

uint32_t Number(const TESForm* apForm)
{
    return apForm ? apForm->formID : 0;
}

uint32_t Mask(const TESForm& aForm)
{
    constexpr uint32_t mask = TESObjectREFR::CHANGE_FORM_FLAGS | TESObjectREFR::CHANGE_REFR_MOVE |
                              TESObjectREFR::CHANGE_REFR_CELL_CHANGED | TESObjectREFR::CHANGE_REFR_SCALE |
                              TESObjectREFR::CHANGE_REFR_EXTRA_OWNERSHIP | TESObjectREFR::CHANGE_OBJECT_EXTRA_LOCK |
                              TESObjectREFR::CHANGE_OBJECT_EMPTY | TESObjectREFR::CHANGE_OBJECT_OPEN_STATE |
                              TESObjectREFR::CHANGE_REFR_ANIMATION | TESObjectREFR::CHANGE_REFR_EXTRA_GAME_ONLY;
    return aForm.formType == FormType::Cell ? 10u : mask;
}

bool RecordedChange(const TESForm& aForm, bool aPoseOnly)
{
    constexpr uint32_t pose = TESObjectREFR::CHANGE_REFR_ANIMATION | TESObjectREFR::CHANGE_OBJECT_OPEN_STATE;
    const auto mask = aPoseOnly ? Mask(aForm) & pose : Mask(aForm);
    auto* game = BGSSaveLoadGame::Get();
    return game && mask && game->HasChange(aForm, mask);
}

uint32_t Saved(const TESForm& aForm)
{
    auto* game = BGSSaveLoadGame::Get();
    const auto wanted = Mask(aForm);
    return game && game->HasChange(aForm, wanted) ? game->ChangeFlags(aForm, wanted) : 0;
}

const ExtraTeleport* Destination(const TESObjectREFR& aObject)
{
    return static_cast<ExtraTeleport*>(aObject.extraData.GetByType(ExtraDataType::Teleport));
}

bool Passage(const TESObjectREFR& aRef)
{
    return aRef.baseForm && aRef.baseForm->formType == FormType::Door && Destination(aRef);
}

bool PlacedHazard(const TESObjectREFR* apRef)
{
    return apRef && apRef->formType == FormType::PlacedHazard && apRef->IsTemporary() && apRef->baseForm &&
           apRef->baseForm->formType == FormType::Hazard && !apRef->baseForm->IsTemporary();
}

ObjectKind Kind(const TESObjectREFR& aRef)
{
    switch (aRef.baseForm->formType)
    {
    case FormType::Door:
        return Destination(aRef) ? ObjectKind::Passage : ObjectKind::Door;
    case FormType::Container:
        return ObjectKind::Chest;
    case FormType::Activator:
        return ObjectKind::Activator;
    case FormType::Furniture:
        return aRef.IsActivatorFurniture() ? ObjectKind::Lever : ObjectKind::Other;
    case FormType::Tree:
    case FormType::Flora:
        return ObjectKind::Plant;
    default:
        return ObjectKind::Other;
    }
}
} // namespace

void SetWorldQueries(WorldQueries aQueries)
{
    s_queries = aQueries;
}

const WorldQueries& Queries()
{
    return s_queries;
}

bool WorldRefs::Placeable(const TESForm& aBase)
{
    return Queries().placeable(BaseType(aBase.formType));
}

bool WorldRefs::Physical(const TESObjectREFR* apRef)
{
    if (!apRef || apRef->formType != FormType::Reference || !apRef->baseForm)
        return false;
    return Queries().physical(BaseType(apRef->baseForm->formType), apRef->IsTemporary(),
                              apRef->baseForm->IsTemporary(), ItemBase(apRef->baseForm));
}

HeldObject::HeldObject(ObjectAddress aAddress) : m_form(aAddress.form)
{
    ENGINE_FUNCTION(resolve, 17201);
    if (aAddress.handle)
        resolve(aAddress.handle, m_ref);
}

HeldObject::~HeldObject()
{
    if (m_ref)
        m_ref->handleRefObject.DecRefHandle();
}

TESObjectREFR* HeldObject::Get() const&
{
    if (!m_ref || (m_form && m_ref->formID != m_form))
        return nullptr;
    return WorldRefs::Physical(m_ref) || PlacedHazard(m_ref) ? m_ref : nullptr;
}

ObjectAddress WorldRefs::Spawned(uint32_t aHandle)
{
    const HeldObject held({0, aHandle});
    return {Number(held.Get()), aHandle};
}

void WorldRefs::Record(ObjectAddress aObject, uint32_t aFields, uint32_t aRecorded)
{
    const HeldObject held(aObject);
    auto* ref = held.Get();
    auto* game = BGSSaveLoadGame::Get();
    if (!ref || ref->IsTemporary() || ref->IsDeleted() || !game || !ref->GetParentCellEx() ||
        !ref->GetParentCellEx()->IsFullyLoaded())
        return;
    const ScopedSet scope(applying, true);
    // Only the independently addressable rows. Havok and a change of cell own their own placement.
    using R = TESObjectREFR;
    const auto flags = [&](uint32_t fields) -> uint32_t {
        uint32_t mask{};
        if (fields & ObjectLocked)
            mask |= R::CHANGE_OBJECT_EXTRA_LOCK;
        if (fields & ObjectOpen)
            mask |= R::CHANGE_OBJECT_OPEN_STATE;
        if (fields & ObjectHarvest)
            mask |= R::CHANGE_OBJECT_EMPTY;
        if (fields & ObjectOwner)
            mask |= R::CHANGE_REFR_EXTRA_OWNERSHIP;
        if (fields & ObjectScale)
            mask |= R::CHANGE_REFR_SCALE;
        if ((fields & ObjectMove) && !game->HasChange(*ref, R::CHANGE_REFR_HAVOK_MOVE | R::CHANGE_REFR_CELL_CHANGED))
            mask |= R::CHANGE_REFR_MOVE;
        return mask;
    };
    const auto mask = flags(aFields);
    const auto before = game->ChangeFlags(*ref, mask);
    const auto wanted = flags(aRecorded) & mask;
    if (const auto extra = before & ~wanted)
        ref->UnsetChanged(extra);
    if (const auto missing = wanted & ~before)
        ref->MarkChanged(missing);
}

std::vector<uint32_t> WorldRefs::Attached(ObjectScan aScan) const
{
    const bool access = aScan != ObjectScan::Poses;
    const bool poses = aScan != ObjectScan::ChangesAndAccess;
    std::vector<uint32_t> result;
    auto* world = TES::Get();
    if (!world)
        return result;
    const auto start = std::chrono::steady_clock::now();
    for (auto* cell : world->AttachedCells())
    {
        if (!cell || !cell->IsFullyLoaded())
            continue;
        if (access && cell->IsInterior())
            result.push_back(cell->formID);
        for (auto* ref : cell->GetReferences())
            if (Physical(ref) && (ref->IsTemporary() || (access && Passage(*ref)) || RecordedChange(*ref, poses)))
                result.push_back(ref->formID);
    }
    const auto elapsed = std::chrono::steady_clock::now() - start;
    spdlog::info("WorldRefs::Attached selected {} references in {} us", result.size(),
                 std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count());
    return result;
}

bool HeldObject::Alive() const
{
    // 36459 can unregister a form before releasing its handle. Compare while 17201 still pins the reference.
    return m_ref && m_ref->formID == m_form && !m_ref->IsDeleted() && TESForm::GetById(m_form) == m_ref;
}

bool WorldRefs::Alive(ObjectAddress aObject) const
{
    return HeldObject(aObject).Alive();
}

bool WorldRefs::NeedsInspection(uint32_t aForm, ObjectScan aScan) const
{
    const bool access = aScan != ObjectScan::Poses;
    const bool poseOnly = aScan != ObjectScan::ChangesAndAccess;
    const auto* form = TESForm::GetById(aForm);
    if (!form)
        return false;
    if (form->formType == FormType::Cell)
        return access || RecordedChange(*form, poseOnly);
    if (form->formType != FormType::Reference)
        return false;
    return (access && Passage(*static_cast<const TESObjectREFR*>(form))) || RecordedChange(*form, poseOnly);
}

ObjectAddress WorldRefs::PickTarget()
{
    static const VersionDbPtr<TESObjectREFR*> target(406271);
    auto* ref = target.Get() ? *target.Get() : nullptr;
    if (!Physical(ref))
        return {};
    return {ref->formID, ref->GetHandle().handle.iBits};
}

Activation WorldRefs::Press(TESObjectREFR& aObject)
{
    Activation result{aObject.formID, aObject.baseForm->formID, Kind(aObject)};
    const auto* flags = static_cast<ExtraFlags*>(aObject.extraData.GetByType(ExtraDataType::Flags));
    result.blocked = flags && (flags->flags & ExtraFlags::kBlockActivate);
    if (result.kind == ObjectKind::Door || result.kind == ObjectKind::Chest || result.kind == ObjectKind::Passage)
        if (const auto* lock = aObject.GetLock())
        {
            result.locked = lock->IsLocked();
            result.level = lock->lockLevel;
        }
    if (result.kind == ObjectKind::Door || result.kind == ObjectKind::Chest || result.kind == ObjectKind::Activator)
    {
        const auto open = aObject.GetOpenState();
        result.open = open == TESObjectREFR::kOpen || open == TESObjectREFR::kOpening;
        result.moving = open == TESObjectREFR::kOpening || open == TESObjectREFR::kClosing;
    }
    return result;
}

float WorldRefs::Health(const TESObjectREFR& aRef)
{
    if (!(aRef.formFlags & 0x1000000) || !aRef.baseForm)
        return -1.f;
    if (const auto* extra = static_cast<ExtraObjectHealth*>(aRef.extraData.GetByType(ExtraDataType::ObjectHealth)))
        return extra->health;
    ENGINE_FUNCTION(destructible, 14152);
    const auto* base = destructible(aRef.baseForm);
    return base && base->data ? static_cast<float>(base->data->health) : -1.f;
}

std::optional<ObjectFacts> WorldRefs::Inspect(uint32_t aForm) const
{
    auto* form = TESForm::GetById(aForm);
    if (!form)
        return {};
    ObjectFacts facts;
    auto& state = facts.state;
    if (form->formType == FormType::Cell)
    {
        auto* cell = static_cast<TESObjectCELL*>(form);
        facts.address.form = aForm;
        facts.kind = ObjectKind::Cell;
        facts.recorded = m_recorded(true, Saved(*cell));
        state.owner = Number(cell->GetOwner());
        state.access = cell->GetSavedFlags();
        return facts;
    }
    if (form->formType != FormType::Reference && form->formType != FormType::PlacedHazard)
        return {};
    auto* ref = static_cast<TESObjectREFR*>(form);
    const bool hazard = PlacedHazard(ref);
    if (!hazard && !Physical(ref))
        return {};
    facts.address = {aForm, ref->GetHandle().handle.iBits};
    facts.base = ref->baseForm->formID;
    facts.model = ref->GetNiNode() != nullptr;
    state.flags = {ref->IsDisabled(), ref->IsDeleted(), (ref->formFlags & 0x800000) != 0};
    state.pose = {Number(ref->GetParentCellEx()),
                  {ref->position.x, ref->position.y, ref->position.z},
                  {ref->rotation.x, ref->rotation.y, ref->rotation.z}};
    if (hazard)
    {
        facts.kind = ObjectKind::Hazard;
        return facts;
    }
    facts.recorded = m_recorded(false, Saved(*ref));
    const auto press = Press(*ref);
    facts.kind = press.kind;
    facts.blocked = press.blocked;
    facts.moving = press.moving;
    state.harvested = (ref->formFlags & 0x2000) != 0;
    state.open = press.open;
    state.lock = {press.locked, press.level};
    state.health = Health(*ref);
    state.scale = ref->scale;
    state.owner = Number(ref->GetOwner());
    return facts;
}

std::string WorldRefs::Pose(ObjectAddress aObject) const
{
    const HeldObject held(aObject);
    std::string graphs;
    auto* ref = held.Get();
    if (!ref || !ref->GetNiNode() || !ref->SaveGraphs(graphs) || graphs.size() > 65535)
        return {};
    return graphs;
}
} // namespace Coop::Native
