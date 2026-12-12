#include <Forms/TESBoundObject.h>
#include <Forms/TESObjectCELL.h>
#include <Functions/Forms.h>
#include <Functions/Graphics.h>
#include <Functions/References.h>
#include <NetImmerse/NiControllerSequence.h>
#include <NetImmerse/NiNode.h>
#include <NetImmerse/NiUpdateData.h>
#include <ScopedSet.h>
#include <TES.h>
#include <adapters/World/WorldRefs.h>

namespace Coop::Native
{
namespace
{
template <class T> void Owner(T& aObject, uint32_t aOwner)
{
    auto* owner = aOwner ? TESForm::GetById(aOwner) : nullptr;
    if (!aOwner || (owner && (owner->formType == FormType::Faction || owner->formType == FormType::Npc)))
        aObject.SetOwner(owner);
}

void SetFlags(TESObjectREFR& aRef, ObjectStatus aFlags)
{
    ENGINE_FUNCTION(destroyed, 14649);
    if (aFlags.destroyed != ((aRef.formFlags & 0x800000) != 0))
        destroyed(&aRef, aFlags.destroyed);
    if (aFlags.disabled || aFlags.deleted)
    {
        if (!aRef.IsDisabled())
            aRef.DisableImpl();
        if (aFlags.deleted)
            aRef.SetDelete(true);
    }
    else if (aRef.IsDisabled())
        aRef.EnableImpl();
}

void SetLock(TESObjectREFR& aRef, ObjectLock aLock)
{
    auto* lock = aRef.GetLock();
    if (!lock && (aLock.locked || aLock.level))
        lock = aRef.CreateLock();
    if (!lock)
        return;
    lock->lockLevel = aLock.level;
    lock->SetLock(aLock.locked);
    ENGINE_FUNCTION(changed, 19512);
    changed(&aRef);
}

void Harvest(TESObjectREFR& aRef, bool aPicked)
{
    ENGINE_FUNCTION(harvested, 14647);
    ENGINE_FUNCTION(model, 14865);
    harvested(&aRef, aPicked);
    aRef.MarkChanged(TESObjectREFR::CHANGE_OBJECT_EMPTY);
    if (auto* node = aRef.GetNiNode())
        model(&aRef, node);
}

TESObjectCELL* Cell(uint32_t aForm)
{
    auto* form = TESForm::GetById(aForm);
    return form && form->formType == FormType::Cell ? static_cast<TESObjectCELL*>(form) : nullptr;
}

NiPoint3 Point(const std::array<float, 3>& aPoint)
{
    return NiPoint3(glm::vec3{aPoint[0], aPoint[1], aPoint[2]});
}

void Move(TESObjectREFR& aRef, const ObjectPose& aPose)
{
    auto* cell = Cell(aPose.cell);
    if (!cell)
        return;
    // MoveTo disables and re-enables the object. In particular, that breaks placeable water.
    if (cell != aRef.GetParentCellEx())
    {
        if (!cell->IsFullyLoaded() || aRef.baseForm->formType == FormType::Activator)
            return;
        aRef.MoveTo(cell, Point(aPose.position));
    }
    constexpr char axes[] = {'X', 'Y', 'Z'};
    for (int i = 0; i < 3; ++i)
    {
        if (aRef.position[i] != aPose.position[i])
            aRef.SetPositionOnAxis(axes[i], aPose.position[i]);
        if (aRef.rotation[i] != aPose.rotation[i])
            aRef.SetAngleOnAxis(axes[i], glm::degrees(aPose.rotation[i]));
    }
}

bool Placeable(FormType aType)
{
    return aType == FormType::Activator || aType == FormType::Door || aType == FormType::Container ||
           aType == FormType::MovableStatic || aType == FormType::Static || aType == FormType::Furniture ||
           aType == FormType::Tree || aType == FormType::Flora;
}
} // namespace

std::optional<ObjectAddress> WorldRefs::Create(const ObjectReport& aObject)
{
    const auto& pose = aObject.state.pose;
    auto* cell = Cell(pose.cell);
    auto* base = TESForm::GetById(aObject.base);
    auto* manager = ModManager::Get();
    if (!manager || !cell || (!cell->IsInterior() && !cell->worldspace) || !base || !Placeable(base->formType))
        return {};
    auto position = Point(pose.position);
    auto rotation = Point(pose.rotation);
    const ScopedSet scope(applying, true);
    uint32_t handle{}, noRoom{};
    ENGINE_FUNCTION(create, 13723);
    create(manager, handle, base, &position, &rotation, cell->IsInterior() ? cell : nullptr, cell->worldspace,
           nullptr, 0, reinterpret_cast<uintptr_t>(&noRoom), 0, 1);
    const auto result = Spawned(handle);
    if (result.form < 0xff000000)
        return {};
    return result;
}

void WorldRefs::Damage(TESObjectREFR& aRef, float aTarget) const
{
    ENGINE_FUNCTION(repair, 14181);
    ENGINE_FUNCTION(damage, 19526);
    auto before = Health(aRef);
    if (before < 0.f || !aRef.GetNiNode())
        return;
    if (before < aTarget)
    {
        repair(&aRef);
        before = Health(aRef);
    }
    // DamageObject can stop at a capped stage. numStages is an int8.
    for (int stage = 0; stage < 127 && before > aTarget; ++stage)
    {
        damage(&aRef, before - aTarget, true);
        const auto after = Health(aRef);
        if (!m_more(before, after, aTarget))
            break;
        before = after;
    }
}

void WorldRefs::Apply(ObjectAddress aObject, const ObjectReport& aReport, NativeEdit aEdit)
{
    const ScopedSet scope(applying, true);
    const auto fields = aEdit.fields;
    const auto& state = aReport.state;
    if (!aReport.base)
    {
        if (auto* cell = Cell(aObject.form))
        {
            if (fields & ObjectOwner)
                Owner(*cell, state.owner);
            if (fields & CellAccess)
                cell->SetSavedFlags(state.access & TESObjectCELL::kSavedFlags);
        }
        return;
    }
    const HeldObject held(aObject);
    auto* ref = held.Get();
    if (!ref || ref->IsDeleted() || ref->baseForm->formID != aReport.base)
        return;
    if (fields & ObjectFlags)
        SetFlags(*ref, state.flags);
    if (ref->IsDeleted())
        return;
    if (fields & ObjectOwner)
        Owner(*ref, state.owner);
    if (fields & ObjectLocked)
        SetLock(*ref, state.lock);
    if (fields & ObjectHarvest)
        Harvest(*ref, state.harvested);
    if (fields & ObjectMove)
        Move(*ref, state.pose);
    if (fields & ObjectScale)
        ref->SetScale(state.scale / 100.f);
    if (fields & ObjectHealth)
        Damage(*ref, state.health);
    if (fields & ObjectOpen)
    {
        // A previous interrupted lid must not open its activator's menu on this update.
        ref->extraData.RemoveByType(ExtraDataType::OpenCloseActivateRef);
        ref->SetOpenState(state.open, aEdit.snap);
    }
    if (fields & ObjectPhysics)
        if (auto* node = ref->GetNiNode())
            node->SetMotionType(state.motion.type, true, false, state.motion.activate);
    if ((fields & ObjectGraph) && !aReport.graph.empty() && ref->LoadGraphs(aReport.graph))
        if (auto* node = ref->GetNiNode())
            node->Update(NiUpdateData::kDirty);
}

void WorldRefs::Finish(TESObjectREFR& aRef, NiControllerSequence& aTo, float aOffset)
{
    auto* node = aRef.GetNiNode();
    if (!node || aTo.state != NiControllerSequence::kInactive || !aTo.Activate(0, false, 1.f, 0.f))
        return;
    aTo.offset = aOffset;
    node->Update(NiUpdateData::kDirty);
    aTo.Deactivate();
    ENGINE_FUNCTION(collision, 78383);
    collision(node, true);
}
} // namespace Coop::Native
