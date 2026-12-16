#include <Messages/ObjectMessages.h>
#include <core/Lookup.h>
#include <world/HostObjects.h>
#include <world/rules/Activation.h>
#include <world/rules/Changes.h>
#include <world/rules/State.h>
#include <world/rules/Traps.h>

namespace Coop
{
void HostObjects::Saved(GameLoop, ActionId aOldest)
{
    // No pending file predates this boundary. Even if the write fails, the next save carries these edits.
    // Attached guests can still request a fresh value.
    std::erase_if(m_records, [aOldest](const auto& row) {
        return !RequiresSnapshot(row.second.recorded, aOldest);
    });
}

uint32_t HostObjects::ReferenceFields(ObjectId aId, uint32_t aFields) const
{
    const bool simulated = QueryPhysics(aId, aFields) && m_simulated && m_simulated(SubjectId{aId.form});
    return ReferenceMask(aId, aFields, simulated);
}

void HostObjects::Snapshot(WorldPort& aPort, const Record& aRecord, PlayerId aPlayer)
{
    auto [state, animated] = BeginSnapshot(aRecord);
    state.fields = ReferenceFields(state.id, state.fields);
    if (animated)
        if (const auto pose = SnapshotPose(state, Read(aPort, state.id)))
            state.graph = aPort.Pose(*pose);
    if (const auto report = FinishSnapshot(std::move(state), animated))
        m_out.SendTo(aPlayer, MessageFrom<NotifyObjectState>(*report));
}

void HostObjects::Capture(WorldPort& aPort, ObjectDirty aChange, ActionId aUsed)
{
    const auto id = Id(aChange.form);
    const auto object = Read(aPort, id);
    if (!object)
        return;
    if (ExpiredHazard(object->kind, object))
        return Gone(id.form);
    const auto fields = ReferenceFields(id, Applicable(*object, aChange.fields));
    auto capture = CaptureObject(id, *object, fields, aUsed, Find(m_records, id.form));
    if (capture.record)
    {
        if (capture.stamp)
            capture.record->recorded = m_out.NewAction();
        m_records[id.form] = std::move(*capture.record);
    }
    if (capture.delivery == ObjectDelivery::Broadcast)
        m_out.Broadcast(MessageFrom<NotifyObjectState>(capture.change));
    else if (capture.delivery == ObjectDelivery::Publish)
        m_out.Publish(MessageFrom<NotifyObjectState>(capture.change));
}

void HostObjects::Clip(WorldPort& aPort, const ObjectClip& aClip)
{
    const auto here = Read(aPort, aClip.id);
    if (auto record = RecordClip(aClip.id, here, Find(m_records, aClip.id.form)))
    {
        m_records[aClip.id.form] = std::move(*record);
        m_out.Broadcast(MessageFrom<NotifyObjectClip>(aClip), m_here);
    }
}

void HostObjects::Gone(uint32_t aForm)
{
    const auto old = m_records.extract(aForm);
    if (old.empty())
        return;
    m_transient.Forget(aForm);
    m_picks.erase(aForm);
    m_cuts.erase(aForm);
    ObjectReport gone{old.mapped().latest.id, old.mapped().latest.base, {}, ObjectFlags};
    gone.state.flags = {true, true};
    m_out.Publish(MessageFrom<NotifyObjectState>(gone));
}

std::optional<ObjectAddress> HostObjects::CreatedChest(ObjectId aId) const
{
    return RestChest(aId, Find(m_records, aId.form));
}

void HostObjects::Create(WorldPort& aPort, ObjectAddress aObject, ObjectOrigin aOrigin)
{
    if (BeginPlacement(aOrigin))
        m_transient.Placed();
    const auto here = aPort.Inspect(aObject.form);
    auto plan = PlanPlacement(aObject, aOrigin, here, Find(m_records, aObject.form), m_transient.Matches(aObject));
    if (plan.step == BirthStep::ProbeBlast)
        plan = InspectBirth(aOrigin, aPort.Alive(aObject));
    if (plan.step == BirthStep::Ignore)
        return;
    if (plan.retire)
        Gone(aObject.form);
    m_transient.Forget(aObject.form);
    if (plan.step == BirthStep::Local)
    {
        if (plan.track)
            m_transient.Remember(aObject);
        return;
    }
    if (!here)
        return;
    const auto record = PlacementRecord(plan, *here, m_out.NewAction());
    if (!record)
        return;
    m_records.emplace(aObject.form, *record);
    if (plan.track)
        m_transient.Remember(aObject);
    m_out.Publish(MessageFrom<NotifyObjectState>(record->latest));
}

void HostObjects::Flush(WorldPort& aPort)
{
    if (!m_appeared.empty())
        for (const auto& event : m_events)
            if (const auto form = SupersededAttachment(event))
                m_appeared.erase(*form);
    for (const auto form : m_appeared)
    {
        const auto step = CheckAttachment(form, m_records.contains(form), m_cuts.contains(form));
        const bool needsPose = step == AttachmentStep::CheckPose && aPort.NeedsInspection(form, ObjectScan::Poses);
        if (!ShouldReadAttachment(step, needsPose))
            continue;
        if (step == AttachmentStep::Adopt)
            if (const auto saved = aPort.Inspect(form))
                Create(aPort, saved->address, ObjectOrigin::Attached);
        const auto object = Read(aPort, Id(form));
        if (!object)
            continue;
        const auto damage = DeferredDamage(Id(form), *object, Find(m_cuts, form));
        if (damage != CutStep::Keep)
        {
            const auto cut = m_cuts.extract(form);
            if (damage == CutStep::Apply)
            {
                aPort.Apply(object->address, cut.mapped(), {ObjectHealth});
                Capture(aPort, {form, kDamageCapture});
            }
        }
        auto* record = Find(m_records, form);
        const auto pose = PoseAttachment(*object, record);
        if (pose.lid && record)
        {
            record->poseLid = false;
            aPort.Apply(object->address, record->latest, {ObjectOpen, true});
        }
        if (pose.capture)
            Capture(aPort, {form, pose.capture});
    }

    // Multiple axes and change flags in a native operation need only one read. Do not fold across a clip.
    std::map<uint32_t, ObjectDirty> dirty;
    const auto flush = [&] {
        for (const auto& [form, change] : dirty)
        {
            auto step = CheckDirty(form, m_records.contains(form));
            if (step == DirtyStep::CheckBirth)
                step = RecheckBirth(Read(aPort, Id(form)).has_value());
            if (step == DirtyStep::Probe)
                m_transient.CheckOne(aPort, form);
            else if (step == DirtyStep::Retire)
                Gone(form);
            else
                Capture(aPort, change);
        }
        dirty.clear();
    };
    for (auto& event : m_events)
    {
        if (const auto* change = std::get_if<ObjectDirty>(&event))
        {
            auto& row = dirty[change->form];
            row.form = change->form;
            row.fields |= change->fields;
            continue;
        }
        flush();
        if (const auto* birth = std::get_if<ObjectBirth>(&event))
            Create(aPort, birth->address, birth->origin);
        else if (auto* clip = std::get_if<ObjectClip>(&event))
        {
            clip->id = Id(clip->id.form);
            Clip(aPort, *clip);
        }
        else if (auto* hit = std::get_if<TrapBlow>(&event))
        {
            hit->trap = Id(hit->trap.form);
            const auto* owner = Find(m_players, hit->target.actor);
            if (const auto recipient = BlowRecipient(*hit, owner, m_here))
                m_out.SendTo(*recipient, MessageFrom<NotifyTrapBlow>(*hit));
        }
    }
    flush();
    m_events.clear();
    m_transient.Check(aPort, [&](ObjectAddress ref) {
        // An ordinary blast child was local. Only a shared hazard has a birth to retire.
        if (LostHazard(ref, Find(m_records, ref.form)))
            Gone(ref.form);
    });
}
} // namespace Coop
