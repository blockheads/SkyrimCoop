#include <Messages/ObjectMessages.h>
#include <core/Lookup.h>
#include <world/HostObjects.h>
#include <world/rules/Activation.h>
#include <world/rules/State.h>
#include <world/rules/Traps.h>

namespace Coop
{
void HostObjects::Saved(GameLoop, ActionId aOldest)
{
    // No pending file predates this boundary. Even if the write fails, the next save carries these edits.
    // Attached guests can still request a fresh value.
    std::erase_if(m_records, [aOldest](const auto& row) {
        return row.second.recorded != ActionId{} && row.second.recorded <= aOldest;
    });
}

uint32_t HostObjects::ReferenceFields(ObjectId aId, uint32_t aFields) const
{
    // A simulated prop can also be a world object. Its transform has one writer.
    // Created references still need the move record that gives them a birthplace.
    if ((aFields & ObjectMove) && aId.birth == ActionId{} && m_simulated && m_simulated(SubjectId{aId.form}))
        return aFields & ~ObjectMove;
    return aFields;
}

void HostObjects::Snapshot(WorldPort& aPort, const Record& aRecord, PlayerId aPlayer)
{
    auto state = aRecord.latest;
    state.snap = true;
    state.fields = ReferenceFields(state.id, state.fields);
    if (aRecord.animated)
    {
        if (const auto current = Read(aPort, state.id); current && current->base == state.base)
            state.graph = aPort.Pose(current->address);
        if (!state.graph.empty())
            state.fields |= ObjectGraph;
    }
    if (ValidReport(state))
        m_out.SendTo(aPlayer, MessageFrom<NotifyObjectState>(state));
}

void HostObjects::Capture(WorldPort& aPort, ObjectDirty aChange, ActionId aUsed)
{
    const auto id = Id(aChange.form);
    auto object = Read(aPort, id);
    if (!object)
        return;
    if (object->kind == ObjectKind::Hazard && object->state.flags.deleted)
        return Gone(id.form);
    if (object->kind == ObjectKind::Item && object->state.flags.deleted)
    {
        // The item's own record says it is gone. A reset can bring it back with new flags.
        m_records.erase(id.form);
        return;
    }
    auto fields = ReferenceFields(id, Applicable(*object, aChange.fields));
    if (fields & ObjectGraph)
    {
        // Animation input is ordered separately. A late arrival needs the pose at that time.
        auto& record = m_records[id.form];
        record.address = object->address;
        record.latest.id = id;
        record.latest.base = object->base;
        record.animated = true;
        record.recorded = {};
        fields &= ~ObjectGraph;
    }
    auto* previous = Find(m_records, id.form);
    const auto lastUse = previous ? previous->latest.used : ActionId{};
    if (previous)
        fields &= ~previous->latest.fields | Different(previous->latest.state, object->state);
    if (aUsed == ActionId{})
        aUsed = lastUse;
    if (!fields && aUsed == lastUse)
    {
        // Clearing a save flag can leave the native value intact. Keep it for future arrivals.
        if (previous && !previous->animated)
        {
            const bool saved = SavedObject(previous->latest, object->recorded);
            if (saved != (previous->recorded != ActionId{}))
                previous->recorded = saved ? m_out.NewAction() : ActionId{};
        }
        return;
    }
    const ObjectReport change{id, object->base, aUsed, fields, object->state};
    if (!ValidReport(change))
        return;
    auto& record = m_records[id.form];
    record.address = object->address;
    if (fields & ObjectOpen)
        record.poseLid = !object->model;
    MergeObject(record.latest, change);
    record.recorded = !record.animated && SavedObject(record.latest, object->recorded) ? m_out.NewAction() : ActionId{};
    // A visitor gets the latest placed state at admission, never the trail of intermediate positions.
    // Birth and retirement still have to arrive in order, including reuse of a temporary form number.
    if (id.birth == ActionId{})
        m_out.Broadcast(MessageFrom<NotifyObjectState>(change));
    else
        m_out.Publish(MessageFrom<NotifyObjectState>(change));
}

void HostObjects::Clip(WorldPort& aPort, const ObjectClip& aClip)
{
    const auto here = Read(aPort, aClip.id);
    if (!here || here->state.flags.deleted)
        return;
    auto& record = m_records[aClip.id.form];
    record.address = here->address;
    record.latest.id = aClip.id;
    record.latest.base = here->base;
    record.animated = true;
    record.recorded = {};
    m_out.Broadcast(MessageFrom<NotifyObjectClip>(aClip), m_here);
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
    const auto* record = Find(m_records, aId.form);
    if (!record || record->kind != ObjectKind::Chest || record->latest.id != aId ||
        record->latest.state.flags.deleted)
        return {};
    return record->address;
}

void HostObjects::Create(WorldPort& aPort, ObjectAddress aObject, ObjectOrigin aOrigin)
{
    if (aOrigin != ObjectOrigin::Attached)
        m_transient.Placed();
    const auto here = aPort.Inspect(aObject.form);
    if (!here || !here->base)
    {
        // Even an incomplete first read must not let an attachment adopt a known local child.
        if (aOrigin == ObjectOrigin::Explosion && aPort.Alive(aObject))
        {
            Gone(aObject.form);
            m_transient.Remember(aObject);
        }
        return;
    }
    if (here->address != aObject || here->state.flags.deleted)
        return;
    if (const auto* old = Find(m_records, aObject.form))
    {
        if (old->address == aObject && aOrigin != ObjectOrigin::Explosion)
            return;
        Gone(aObject.form);
    }
    if (aOrigin == ObjectOrigin::Attached && m_transient.Matches(aObject))
        return;
    m_transient.Forget(aObject.form);
    if (!SharePlacement(here->kind, aOrigin))
    {
        // A PHZD is never inferred from an attachment. Other bases can be inherited from a save.
        if (here->kind != ObjectKind::Hazard)
            m_transient.Remember(aObject);
        return;
    }
    const auto fields = ObjectCreate | Applicable(*here, ObjectFlags | ObjectMove | ObjectScale | ObjectOwner |
                                                             ObjectLocked | ObjectOpen | ObjectHealth | ObjectHarvest);
    ObjectReport birth{{aObject.form, m_out.NewAction()}, here->base, {}, fields, here->state};
    birth.snap = aOrigin == ObjectOrigin::Attached;
    if (!ValidReport(birth))
        return;
    m_records.emplace(aObject.form, Record{.latest = birth, .address = aObject, .kind = here->kind});
    if (here->kind == ObjectKind::Hazard)
        m_transient.Remember(aObject);
    m_out.Publish(MessageFrom<NotifyObjectState>(birth));
}

void HostObjects::ReadAppeared(WorldPort& aPort)
{
    // A 3D load can arrive in the same update. The creation has the actual cause and handle.
    if (!m_appeared.empty())
        for (const auto& event : m_events)
            if (const auto* birth = std::get_if<ObjectBirth>(&event))
                m_appeared.erase(birth->address.form);
    for (const auto form : m_appeared)
    {
        // An attachment can pose a model or unblock pending work. Ordinary saved edits are already in the file.
        if (!IsCreated(form) && !m_records.contains(form) && !m_cuts.contains(form) &&
            !aPort.NeedsInspection(form, ObjectScan::Poses))
            continue;
        // The host can start from a save which already contains this reference.
        if (IsCreated(form) && !m_records.contains(form))
            if (const auto saved = aPort.Inspect(form))
                Create(aPort, saved->address, ObjectOrigin::Attached);
        const auto object = Read(aPort, Id(form));
        if (!object)
            continue;
        if (object->model)
        {
            const auto pending = m_cuts.extract(form);
            if (!pending.empty())
            {
                const auto& cut = pending.mapped();
                if (cut.id == Id(form) && cut.base == object->base && !object->state.flags.disabled &&
                    !object->state.flags.deleted && ProposeDamage(object->state.health, cut.state.health))
                {
                    aPort.Apply(object->address, cut, {ObjectHealth});
                    Capture(aPort, {form, kDamageCapture});
                }
            }
        }
        auto* record = Find(m_records, form);
        if (record && record->poseLid && object->model)
        {
            record->poseLid = false;
            aPort.Apply(object->address, record->latest, {ObjectOpen, true});
        }
        if (const auto pose = object->recorded & (ObjectGraph | ObjectOpen))
            Capture(aPort, {form, pose});
    }
}

void HostObjects::Flush(WorldPort& aPort)
{
    ReadAppeared(aPort);
    // Multiple axes and change flags in a native operation need only one read. Do not fold across a clip.
    std::map<uint32_t, ObjectDirty> dirty;
    const auto flush = [&] {
        for (const auto& [form, change] : dirty)
        {
            if (IsCreated(form) && !m_records.contains(form))
                m_transient.CheckOne(aPort, form);
            else if (IsCreated(form) && !Read(aPort, Id(form)))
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
            if (owner && owner->first == hit->target && owner->second != m_here && AcceptBlow(*hit))
                m_out.SendTo(owner->second, MessageFrom<NotifyTrapBlow>(*hit));
        }
        else if (const auto* blast = std::get_if<ScriptBlast>(&event); blast && AcceptBlast(*blast))
            m_out.Broadcast(MessageFrom<NotifyScriptBlast>(*blast), m_here);
    }
    flush();
    m_events.clear();
    m_transient.Check(aPort, [&](ObjectAddress ref) {
        // An ordinary blast child was local. Only a shared hazard has a birth to retire.
        const auto* record = Find(m_records, ref.form);
        if (record && record->address == ref && record->kind == ObjectKind::Hazard)
            Gone(ref.form);
    });
}
} // namespace Coop
