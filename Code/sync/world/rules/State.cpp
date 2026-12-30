#include <algorithm>
#include <cmath>
#include <world/rules/Activation.h>
#include <world/rules/State.h>

namespace Coop
{
uint32_t ChangedFields(uint32_t aFlags)
{
    // TESObjectREFR change flags. Havok and inventory have their own writers.
    uint32_t fields{};
    if (aFlags & 1)
        fields |= ObjectFlags;
    if (aFlags & (2 | 8))
        fields |= ObjectMove;
    if (aFlags & 16)
        fields |= ObjectScale;
    if (aFlags & 64)
        fields |= ObjectOwner;
    if (aFlags & 0x1000)
        fields |= ObjectLocked;
    if (aFlags & 0x200000)
        fields |= ObjectHarvest;
    if (aFlags & 0x800000)
        fields |= ObjectOpen;
    if (aFlags & 0x80000000)
        fields |= ObjectHealth;
    return fields;
}

uint32_t RecordedFields(bool aCell, uint32_t aFlags)
{
    if (aCell)
        return ((aFlags & 2) ? CellAccess : 0u) | ((aFlags & 8) ? ObjectOwner : 0u);
    return ChangedFields(aFlags) | ((aFlags & 0x10000000) ? ObjectGraph : 0u);
}

uint32_t AccessFields(ObjectKind aKind)
{
    // The owner can open a shop without a change on this game. 20223 can borrow a lock from the far door.
    if (aKind == ObjectKind::Cell)
        return CellAccess | ObjectOwner;
    return aKind == ObjectKind::Passage ? ObjectLocked : 0u;
}

bool SharePlacement(ObjectKind aKind, ObjectOrigin aOrigin)
{
    // Each game's explosion makes its own child. Loading a hazard's model cannot prove a new cast.
    return aOrigin == ObjectOrigin::Placed || (aOrigin == ObjectOrigin::Attached && aKind != ObjectKind::Hazard);
}

uint32_t Applicable(const ObjectFacts& aObject, uint32_t aFields)
{
    if (aObject.kind == ObjectKind::Cell)
        return aFields & (ObjectOwner | CellAccess);
    if (aObject.kind == ObjectKind::Hazard)
        return aFields & (aObject.state.pose.cell ? ObjectFlags | ObjectMove : ObjectFlags);
    if (aObject.kind == ObjectKind::Item)
        return aObject.state.flags.deleted ? 0 : aFields & ObjectFlags;
    uint32_t allowed = ObjectFlags | ObjectOwner | ObjectScale | ObjectMove | ObjectGraph;
    if (aObject.kind == ObjectKind::Door || aObject.kind == ObjectKind::Chest || aObject.kind == ObjectKind::Passage)
        allowed |= ObjectLocked;
    // 17922 plays the door before moving the NPC. Only the swing is shared, never the activation.
    if (aObject.kind == ObjectKind::Door || aObject.kind == ObjectKind::Chest || aObject.kind == ObjectKind::Activator ||
        aObject.kind == ObjectKind::Passage)
        allowed |= ObjectOpen;
    if (aObject.kind == ObjectKind::Plant)
        allowed |= ObjectHarvest;
    if (aObject.state.health >= 0.f)
        allowed |= ObjectHealth;
    if (aObject.state.owner >= 0xff000000)
        allowed &= ~ObjectOwner;
    if (!aObject.state.pose.cell)
        allowed &= ~ObjectMove;
    return allowed & aFields;
}

uint32_t RefreshFields(const ObjectFacts& aHere, uint32_t aObserved)
{
    // Every passage is queried for its linked lock. Leave a clean closed door's model alone.
    auto fields = aHere.recorded | aObserved | ObjectFlags | ObjectLocked | ObjectHarvest | ObjectHealth;
    if (aHere.kind != ObjectKind::Passage || aHere.state.open || aHere.moving)
        fields |= ObjectOpen;
    return Applicable(aHere, fields) & ~ObjectGraph;
}

uint32_t Different(const PhysicalState& aHere, const PhysicalState& aWanted)
{
    uint32_t changed{};
    if (aHere.flags != aWanted.flags)
        changed |= ObjectFlags;
    if (aHere.lock != aWanted.lock)
        changed |= ObjectLocked;
    if (aHere.open != aWanted.open)
        changed |= ObjectOpen;
    if (aHere.harvested != aWanted.harvested)
        changed |= ObjectHarvest;
    if (aHere.health != aWanted.health)
        changed |= ObjectHealth;
    if (aHere.pose != aWanted.pose)
        changed |= ObjectMove;
    if (aHere.scale != aWanted.scale)
        changed |= ObjectScale;
    if (aHere.owner != aWanted.owner)
        changed |= ObjectOwner;
    if (aHere.access != aWanted.access)
        changed |= CellAccess;
    return changed;
}

void MergeObject(ObjectReport& aSaved, const ObjectReport& aChange)
{
    aSaved.id = aChange.id;
    aSaved.base = aChange.base;
    aSaved.used = aChange.used;
    aSaved.snap = aChange.snap;
    aSaved.fields |= aChange.fields;
    auto& out = aSaved.state;
    const auto& in = aChange.state;
    const auto fields = aChange.fields;
    if (fields & ObjectFlags)
        out.flags = in.flags;
    if (fields & ObjectLocked)
        out.lock = in.lock;
    if (fields & ObjectOpen)
        out.open = in.open;
    if (fields & ObjectHarvest)
        out.harvested = in.harvested;
    if (fields & ObjectHealth)
        out.health = in.health;
    if (fields & ObjectMove)
        out.pose = in.pose;
    if (fields & ObjectScale)
        out.scale = in.scale;
    if (fields & ObjectOwner)
        out.owner = in.owner;
    if (fields & CellAccess)
        out.access = in.access;
    if (fields & ObjectGraph)
        aSaved.graph = aChange.graph;
}

uint32_t RestFields(const ObjectFacts& aHere, const ObjectReport& aWanted)
{
    // No raw record from the network. Touch only the rows whose values survived placement.
    if (aWanted.id.birth != ActionId{} || aHere.address.form != aWanted.id.form || !aHere.address.handle ||
        aHere.state.flags.deleted || aHere.base != aWanted.base || (Different(aHere.state, aWanted.state) & aWanted.fields))
        return 0;
    return Applicable(aHere, aWanted.fields & kRestRows);
}

bool ValidReport(const ObjectReport& aReport)
{
    const auto fields = aReport.fields;
    const auto& state = aReport.state;
    const auto finite = [](float f) { return std::isfinite(f); };
    if (!ValidObject(aReport.id) || aReport.base >= 0xff000000 || (fields & ~(CellAccess * 2u - 1u)))
        return false;
    if ((fields & ObjectMove) && (!state.pose.cell || !std::ranges::all_of(state.pose.position, finite) ||
                                  !std::ranges::all_of(state.pose.rotation, finite)))
        return false;
    if ((fields & ObjectCreate) && (aReport.id.birth == ActionId{} || !aReport.base || !(fields & ObjectMove)))
        return false;
    if ((fields & ObjectHealth) && (!finite(state.health) || state.health < 0))
        return false;
    if ((fields & ObjectScale) && (state.scale < 1 || state.scale > 1000))
        return false;
    if ((fields & ObjectOwner) && state.owner >= 0xff000000)
        return false;
    if ((fields & ObjectGraph) && (aReport.graph.empty() || aReport.graph.size() > 65535))
        return false;
    return true;
}

ObjectPlan PlanObject(const ObjectFacts& aHere, const ObjectReport& aWanted, uint32_t aFields, bool aSnap)
{
    ObjectPlan result;
    if (aHere.state.flags.deleted || aHere.base != aWanted.base)
        return result;
    const auto changed = Different(aHere.state, aWanted.state);
    auto& apply = result.apply;
    if (aHere.kind == ObjectKind::Hazard)
        aFields = Applicable(aHere, aFields);
    // The trip starts when the pressed load door has opened (17924). Shut before that, it never does.
    if (aHere.kind == ObjectKind::Passage && aHere.pressed && aHere.moving && aHere.state.open)
        aFields &= ~ObjectOpen;
    apply.fields = aFields & (changed | ObjectGraph);
    if (aSnap && (aFields & ObjectOpen))
        apply.fields |= ObjectOpen;
    apply.snap = aSnap;
    if (aWanted.state.flags.deleted)
    {
        apply.fields &= ObjectFlags;
        return result;
    }
    // An unloaded lid still needs the flag. Pose it again when its new model arrives.
    if (!aHere.model || aWanted.state.flags.disabled)
    {
        result.wait = apply.fields & (ObjectHealth | ObjectOpen | ObjectGraph);
        apply.fields &= ~(ObjectHealth | ObjectGraph);
        if (!(changed & ObjectOpen))
            apply.fields &= ~ObjectOpen;
    }
    return result;
}

bool NextDamage(float aBefore, float aAfter, float aTarget)
{
    return aBefore > aAfter && aAfter > aTarget;
}

std::optional<float> EndKey(uint32_t aCycle, float aFrequency, float aEnd)
{
    if (!aCycle || !(aFrequency > 0.f) || !std::isfinite(aFrequency) || !std::isfinite(aEnd / aFrequency))
        return {};
    return aEnd / aFrequency;
}

bool AsksAgain(const ObjectFacts& aHere, const ObjectReport& aWanted, bool aSnap)
{
    if (aHere.kind == ObjectKind::Item)
        return true;
    const auto access = AccessFields(aHere.kind);
    return aWanted.id.birth == ActionId{} && aSnap && access && !(aWanted.fields & ~(access | ObjectFlags));
}

bool KeepClip(uint64_t aSince, uint64_t aNow, bool aModel)
{
    return aModel && aNow >= aSince && aNow - aSince < 15000;
}

bool SavedObject(const ObjectReport& aRow, uint32_t aRecorded)
{
    // ESS has no activation token or birth identity. Pose doors again and keep game-only destruction.
    constexpr auto durable =
        ObjectFlags | ObjectLocked | ObjectHarvest | ObjectMove | ObjectScale | ObjectOwner | CellAccess;
    return aRow.id.birth == ActionId{} && aRow.used == ActionId{} && aRow.fields &&
           (aRow.fields & ~(durable & aRecorded)) == 0;
}

bool SameSavedObject(const ObjectFacts& aHere, const ObjectReport& aHost)
{
    return aHost.snap && aHere.address.form == aHost.id.form && aHere.address.handle && !aHere.state.flags.deleted &&
           aHere.base == aHost.base && aHere.state.pose == aHost.state.pose;
}
} // namespace Coop
