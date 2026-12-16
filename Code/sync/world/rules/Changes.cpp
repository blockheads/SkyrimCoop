#include <algorithm>
#include <world/rules/Activation.h>
#include <world/rules/Changes.h>
#include <world/rules/State.h>

#include <utility>

namespace Coop
{

bool RequiresSnapshot(ActionId aRecorded, ActionId aSave)
{
    return aRecorded == ActionId{} || aRecorded > aSave;
}

bool QueryPhysics(ObjectId aId, uint32_t aFields)
{
    // A created reference still needs the move record that gives it a birthplace.
    return (aFields & ObjectMove) && aId.birth == ActionId{};
}

uint32_t ReferenceMask(ObjectId aId, uint32_t aFields, bool aSimulated)
{
    return aSimulated && QueryPhysics(aId, aFields) ? aFields & ~ObjectMove : aFields;
}

std::optional<ObjectAddress> SnapshotPose(const ObjectReport& aState, const std::optional<ObjectFacts>& aCurrent)
{
    if (!aCurrent || aCurrent->base != aState.base)
        return {};
    return aCurrent->address;
}

std::optional<ObjectReport> FinishSnapshot(ObjectReport aState, bool aAnimated)
{
    if (aAnimated && !aState.graph.empty())
        aState.fields |= ObjectGraph;
    if (!ValidReport(aState))
        return {};
    return aState;
}

bool ExpiredHazard(ObjectKind aKind, const std::optional<ObjectFacts>& aHere)
{
    return aKind == ObjectKind::Hazard && (!aHere || aHere->state.flags.deleted);
}

namespace
{
ObjectHistory AnimateObject(ObjectId aId, const ObjectFacts& aHere, const ObjectHistory* apOld)
{
    // Graph edits and clips use a separate ordered stream. The file cannot restore that pose.
    auto record = apOld ? *apOld : ObjectHistory{};
    record.address = aHere.address;
    record.latest.id = aId;
    record.latest.base = aHere.base;
    record.animated = true;
    record.recorded = {};
    return record;
}
} // namespace

std::optional<ObjectHistory> RecordClip(ObjectId aId, const std::optional<ObjectFacts>& aHere,
                                        const ObjectHistory* apOld)
{
    if (!aHere || aHere->state.flags.deleted)
        return {};
    return AnimateObject(aId, *aHere, apOld);
}

ObjectCapture CaptureObject(ObjectId aId, const ObjectFacts& aHere, uint32_t aFields, ActionId aUsed,
                            const ObjectHistory* apOld)
{
    ObjectCapture result;
    if (aFields & ObjectGraph)
    {
        result.record = AnimateObject(aId, aHere, apOld);
        apOld = &*result.record;
        aFields &= ~ObjectGraph;
    }
    const auto lastUse = apOld ? apOld->latest.used : ActionId{};
    if (apOld)
        aFields &= ~apOld->latest.fields | Different(apOld->latest.state, aHere.state);
    if (aUsed == ActionId{})
        aUsed = lastUse;
    if (!aFields && aUsed == lastUse)
    {
        // Clearing a save flag can leave the native value intact. Keep it for future arrivals.
        if (apOld && !apOld->animated)
        {
            const bool saved = SavedObject(apOld->latest, aHere.recorded);
            if (saved != (apOld->recorded != ActionId{}))
            {
                result.record = *apOld;
                result.record->recorded = {};
                result.stamp = saved;
            }
        }
        return result;
    }
    ObjectReport change{aId, aHere.base, aUsed, aFields, aHere.state};
    if (!ValidReport(change))
        return result;
    if (!result.record)
        result.record = apOld ? *apOld : ObjectHistory{};
    auto& record = *result.record;
    record.address = aHere.address;
    if (aFields & ObjectOpen)
        record.poseLid = !aHere.model;
    MergeObject(record.latest, change);
    record.recorded = {};
    result.stamp = !record.animated && SavedObject(record.latest, aHere.recorded);
    // Admission sends the latest placed state. Only births need their ordered history.
    result.delivery = aId.birth == ActionId{} ? ObjectDelivery::Broadcast : ObjectDelivery::Publish;
    result.change = std::move(change);
    return result;
}

BirthPlan PlanPlacement(ObjectAddress aObject, ObjectOrigin aOrigin, const std::optional<ObjectFacts>& aHere,
                        const ObjectHistory* apOld, bool aTracked)
{
    if (!aHere || !aHere->base)
    {
        // An incomplete first read cannot let a later attachment adopt a known local child.
        return {aOrigin == ObjectOrigin::Explosion ? BirthStep::ProbeBlast : BirthStep::Ignore};
    }
    if (aHere->address != aObject || aHere->state.flags.deleted)
        return {};
    if (apOld && apOld->address == aObject && aOrigin != ObjectOrigin::Explosion)
        return {};
    if (!apOld && aOrigin == ObjectOrigin::Attached && aTracked)
        return {};
    const bool hazard = aHere->kind == ObjectKind::Hazard;
    if (!SharePlacement(aHere->kind, aOrigin))
        return {BirthStep::Local, apOld != nullptr, !hazard};
    const auto fields = ObjectCreate | Applicable(*aHere, ObjectFlags | ObjectMove | ObjectScale | ObjectOwner |
                                                              ObjectLocked | ObjectOpen | ObjectHealth | ObjectHarvest);
    return {BirthStep::Share, apOld != nullptr, hazard, aOrigin == ObjectOrigin::Attached, fields};
}

std::optional<ObjectHistory> PlacementRecord(const BirthPlan& aPlan, const ObjectFacts& aHere, ActionId aBirth)
{
    ObjectReport birth{{aHere.address.form, aBirth}, aHere.base, {}, aPlan.fields, aHere.state};
    birth.snap = aPlan.snap;
    if (!ValidReport(birth))
        return {};
    return ObjectHistory{.latest = birth, .address = aHere.address, .kind = aHere.kind};
}

std::optional<uint32_t> SupersededAttachment(const ObjectEvent& aEvent)
{
    // An explicit birth carries the true cause and handle even if a load arrives in the same update.
    if (const auto* birth = std::get_if<ObjectBirth>(&aEvent))
        return birth->address.form;
    return {};
}

AttachmentStep CheckAttachment(uint32_t aForm, bool aKnown, bool aPending)
{
    if (aKnown)
        return AttachmentStep::Read;
    if (aForm >= 0xff000000)
        return AttachmentStep::Adopt;
    return aPending ? AttachmentStep::Read : AttachmentStep::CheckPose;
}

CutStep DeferredDamage(ObjectId aId, const ObjectFacts& aHere, const ObjectReport* apCut)
{
    if (!aHere.model || !apCut)
        return CutStep::Keep;
    if (apCut->id != aId || apCut->base != aHere.base || aHere.state.flags.disabled || aHere.state.flags.deleted ||
        !ProposeDamage(aHere.state.health, apCut->state.health))
        return CutStep::Drop;
    return CutStep::Apply;
}

AttachmentPose PoseAttachment(const ObjectFacts& aHere, const ObjectHistory* apRecord)
{
    return {apRecord && apRecord->poseLid && aHere.model, aHere.recorded & (ObjectGraph | ObjectOpen)};
}

DirtyStep CheckDirty(uint32_t aForm, bool aKnown)
{
    if (aForm < 0xff000000)
        return DirtyStep::Capture;
    return aKnown ? DirtyStep::CheckBirth : DirtyStep::Probe;
}

bool LostHazard(ObjectAddress aLost, const ObjectHistory* apRecord)
{
    return apRecord && apRecord->address == aLost && apRecord->kind == ObjectKind::Hazard;
}

ProbeBatch LifetimeProbes(size_t aDue, size_t aHandles)
{
    const auto due = std::min(aDue, aHandles);
    const auto count = std::min<size_t>(due, 4);
    return {count, due - count};
}

SnapshotRead BeginSnapshot(const ObjectHistory& aRecord)
{
    auto state = aRecord.latest;
    state.snap = true;
    return {std::move(state), aRecord.animated};
}

std::optional<ObjectAddress> RestChest(ObjectId aId, const ObjectHistory* apRecord)
{
    if (!apRecord || apRecord->kind != ObjectKind::Chest || apRecord->latest.id != aId ||
        apRecord->latest.state.flags.deleted)
        return {};
    return apRecord->address;
}

BirthPlan InspectBirth(ObjectOrigin aOrigin, bool aAlive)
{
    if (aOrigin == ObjectOrigin::Explosion && aAlive)
        return {BirthStep::Local, true, true};
    return {};
}

bool BeginPlacement(ObjectOrigin aOrigin)
{
    return aOrigin != ObjectOrigin::Attached;
}

bool ShouldReadAttachment(AttachmentStep aStep, bool aNeedsPose)
{
    return aStep != AttachmentStep::CheckPose || aNeedsPose;
}

DirtyStep RecheckBirth(bool aPresent)
{
    return aPresent ? DirtyStep::Capture : DirtyStep::Retire;
}

bool CheckHazard(ObjectKind aKind, bool aJoining)
{
    return aJoining && aKind == ObjectKind::Hazard;
}
} // namespace Coop
