#include <Messages/ObjectMessages.h>
#include <core/Lookup.h>
#include <world/WorldObjects.h>
#include <world/rules/Activation.h>
#include <world/rules/State.h>

namespace Coop
{
void WorldObjects::Rest(GameLoop, ActorLife aPlayer, ActionId aCompleted, uint64_t aNow)
{
    m_completed = aCompleted;
    m_verify.clear();
    // Some resets remove the very change bit that would find the reference after fast-forward.
    if (aCompleted == ActionId{})
        m_attached.clear();
    for (const auto form : m_port->Attached(ObjectScan::ChangesAndAccess))
    {
        const auto id = Shared(form);
        if (!ValidObject(id))
            continue;
        if (const auto here = Here(id))
            m_attached[id] |= here->recorded | AccessFields(here->kind);
    }
    if (aCompleted == ActionId{})
        return;
    for (const auto& [id, fields] : m_attached)
    {
        ObjectUse refresh{aPlayer, id, ObjectVerb::Refresh, aCompleted};
        refresh.observed = fields;
        m_session.Send(MessageFrom<RequestObjectUse>(refresh));
    }
    m_until = aNow + 15000;
}

void WorldObjects::VerifyRest(uint64_t aNow)
{
    if (m_completed != ActionId{} && aNow >= m_until)
    {
        m_attached.clear();
        m_verify.clear();
        m_completed = {};
    }
    // Each reliable answer carries the entire placement. Recheck on a later frame.
    std::erase_if(m_verify, [&](const auto& row) {
        const auto& [id, check] = row;
        if (m_work.contains(id))
            return false;
        const auto* entry = Find(m_records, id);
        if (!entry)
            return true;
        if (entry->waiting)
            return false;
        const auto here = Here(id);
        if (!here || here->address != check.address)
            return true;
        const auto fields = RestFields(*here, entry->latest) & check.fields;
        if (!fields)
            return false;
        if ((here->recorded ^ check.recorded) & fields)
            m_port->Record(here->address, fields, check.recorded);
        return true;
    });
}

void WorldObjects::Wake(uint32_t aForm, ActorLife aPlayer)
{
    const auto id = Shared(aForm);
    if (!ValidObject(id))
        return;
    auto* record = Find(m_records, id);
    const auto scan = m_initial ? ObjectScan::PosesAndAccess : ObjectScan::ChangesAndAccess;
    if (!record && !m_port->NeedsInspection(aForm, scan))
        return;
    const auto object = Here(id);
    const auto access = object ? AccessFields(object->kind) : 0u;
    if (record)
    {
        // The incoming file and a rebuilt 3D need a pose, never an old activation.
        record->waiting |= record->latest.fields & ~(ObjectGraph | access);
        if (record->waiting)
            m_work.insert(id);
    }
    if (!object)
        return;
    if (access || (record && record->animated) ||
        (object->recorded && (!record || (object->recorded & ~record->latest.fields))))
    {
        ObjectUse refresh{aPlayer, id, ObjectVerb::Refresh};
        refresh.observed = object->recorded | access;
        m_session.Send(MessageFrom<RequestObjectUse>(refresh));
    }
}

void WorldObjects::Apply(Replica& aRecord, uint32_t aFields, bool aSnap)
{
    const auto& wanted = aRecord.latest;
    const auto id = wanted.id;
    if ((wanted.fields & ObjectCreate) && !aRecord.address && !wanted.state.flags.deleted)
    {
        if (aSnap && !m_created.contains(id.form))
        {
            // A local placement can match the host's number, base and pose. Compare the allocation too.
            const auto saved = m_port->Inspect(id.form);
            if (saved && !m_madeHere.Matches(saved->address) && SameSavedObject(*saved, wanted))
                aRecord.address = saved->address;
        }
        if (!aRecord.address)
            aRecord.address = m_port->Create(wanted);
        if (aRecord.address)
            m_created[aRecord.address->form] = id;
    }
    const auto here = Here(id);
    if (!here)
    {
        aRecord.waiting |= aFields;
        return;
    }
    if ((aFields & ObjectOpen) && !wanted.state.open)
        m_input->Closed(here->address.form);
    if (auto* check = Find(m_verify, id); check && !check->address.form)
        check->address = here->address;
    const auto plan = PlanObject(*here, wanted, aFields, aSnap);
    if (plan.apply.fields)
        m_port->Apply(here->address, wanted, plan.apply);
    aRecord.waiting = (aRecord.waiting & ~aFields) | plan.wait;
    // A fresh answer comes at each attachment. Do not keep a row per shop and passage ever visited.
    if (aSnap && id.birth == ActionId{} && AccessFields(here->kind) &&
        !(wanted.fields & ~(AccessFields(here->kind) | ObjectFlags)) && !aRecord.waiting && !aRecord.animated)
        aRecord.latest = {};
}

void WorldObjects::Present(ObjectId aId, uint64_t aNow)
{
    auto& record = m_records.at(aId);
    // A repair received with the new model cancels the deferred cut before it can drop debris.
    for (const auto& next : record.ordered)
    {
        const auto* update = std::get_if<ObjectReport>(&next);
        if (!update || !record.waiting)
            break;
        record.waiting &= ~update->fields;
    }
    if (record.waiting)
        Apply(record, record.waiting, true);
    while (!record.ordered.empty())
    {
        auto& item = record.ordered.front();
        if (const auto* edit = std::get_if<ObjectReport>(&item))
        {
            if (edit->fields & ObjectGraph)
                record.animated = true;
            MergeObject(record.latest, *edit);
            Apply(record, edit->fields, edit->snap);
            if (edit->state.flags.deleted && aId.birth != ActionId{})
            {
                if (record.address && Shared(record.address->form) == aId)
                    m_created.erase(record.address->form);
                m_records.erase(aId);
                m_used.erase(aId);
                return;
            }
        }
        else
        {
            const auto& pending = std::get<PlayClip>(item);
            const auto here = Here(aId);
            if (here && KeepClip(pending.since, aNow, here->model))
            {
                m_port->KeepMoving(here->address);
                if (!m_port->Play(here->address, pending.clip.event))
                {
                    // PlayAnimation can reject the return swing until this game's forward clip has ended.
                    m_work.insert(aId);
                    return;
                }
            }
        }
        record.ordered.pop_front();
    }
    if (record.latest.id == ObjectId{} && !record.animated)
        m_records.erase(aId);
}
} // namespace Coop
