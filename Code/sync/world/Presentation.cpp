#include <Messages/ObjectMessages.h>
#include <core/Lookup.h>
#include <world/WorldObjects.h>
#include <world/rules/Activation.h>
#include <world/rules/Presentation.h>

namespace Coop
{
void WorldObjects::Rest(GameLoop, ActorLife aPlayer, ActionId aCompleted, uint64_t aNow)
{
    m_completed = aCompleted;
    m_verify.clear();
    const auto scan = ScanRest(aCompleted, aNow);
    if (scan.reset)
        m_attached.clear();
    for (const auto form : m_port->Attached(ObjectScan::ChangesAndAccess))
    {
        const auto id = Shared(form);
        if (!ValidObject(id))
            continue;
        if (const auto here = Here(id))
            m_attached[id] = RestObservation(m_attached[id], *here);
    }
    if (!scan.until)
        return;
    for (const auto& [id, fields] : m_attached)
        m_session.Send(MessageFrom<RequestObjectUse>(RestRequestFor(aPlayer, id, aCompleted, fields)));
    m_until = *scan.until;
}

void WorldObjects::VerifyRest(uint64_t aNow)
{
    if (RestTimedOut(m_completed, m_until, aNow))
    {
        m_attached.clear();
        m_verify.clear();
        m_completed = {};
    }
    // Each reliable answer carries the entire placement. Recheck on a later frame.
    std::erase_if(m_verify, [&](const auto& row) {
        const auto& [id, check] = row;
        const auto* entry = Find(m_records, id);
        const auto step = BeginVerification(m_work.contains(id), entry ? &entry->waiting : nullptr);
        if (step != VerifyStep::Read || !entry)
            return step == VerifyStep::Finish;
        const auto here = Here(id);
        const auto plan = VerifyPlacement(check, entry->latest, here);
        if (plan.record)
            m_port->Record(here->address, plan.record, check.recorded);
        return plan.finish;
    });
}

void WorldObjects::Wake(uint32_t aForm, ActorLife aPlayer)
{
    const auto id = Shared(aForm);
    if (!ValidObject(id))
        return;
    auto* record = Find(m_records, id);
    if (!record && !m_port->NeedsInspection(aForm, AttachmentScan(m_initial)))
        return;
    const auto wake = WakeObject(id, aPlayer, record ? &record->latest : nullptr, record ? record->waiting : 0u,
                                 record && record->animated, Here(id));
    if (record)
        record->waiting = wake.waiting;
    if (wake.waiting)
        m_work.insert(id);
    if (wake.request)
        m_session.Send(MessageFrom<RequestObjectUse>(*wake.request));
}

void WorldObjects::Apply(Replica& aRecord, uint32_t aFields, bool aSnap)
{
    const auto& wanted = aRecord.latest;
    const auto id = wanted.id;
    const auto start = BeginReplica(wanted, aRecord.address.has_value(), aSnap, m_created.contains(id.form));
    if (start != ReplicaStart::Inspect)
    {
        if (start == ReplicaStart::Adopt)
        {
            const auto saved = m_port->Inspect(id.form);
            aRecord.address = AdoptReplica(wanted, saved, saved && m_madeHere.Matches(saved->address));
        }
        if (!aRecord.address)
            aRecord.address = m_port->Create(wanted);
        if (aRecord.address)
            m_created[aRecord.address->form] = id;
    }
    const auto here = Here(id);
    auto* check = Find(m_verify, id);
    const auto plan = PresentObject(wanted, aRecord.waiting, aFields, aSnap, aRecord.animated, here, check);
    if (plan.close && here)
        m_input->Closed(here->address.form);
    if (plan.verify && here && check)
        check->address = here->address;
    if (plan.apply.fields && here)
        m_port->Apply(here->address, wanted, plan.apply);
    aRecord.waiting = plan.waiting;
    if (plan.forget)
        aRecord.latest = {};
}

void WorldObjects::Present(ObjectId aId, uint64_t aNow)
{
    auto& record = m_records.at(aId);
    // A repair received with the new model cancels the deferred cut before it can drop debris.
    for (const auto& next : record.ordered)
    {
        const auto pending = PendingBeforeEdit(record.waiting, std::get_if<ObjectReport>(&next));
        if (!pending)
            break;
        record.waiting = *pending;
    }
    if (record.waiting)
        Apply(record, record.waiting, true);
    while (!record.ordered.empty())
    {
        auto& item = record.ordered.front();
        if (const auto* edit = std::get_if<ObjectReport>(&item))
        {
            auto update = MergeReplica(std::move(record.latest), record.animated, *edit);
            record.latest = std::move(update.latest);
            record.animated = update.animated;
            Apply(record, edit->fields, edit->snap);
            if (update.retire)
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
            auto step = ReplayClip(pending.since, aNow, here, {});
            if (step == ClipReplay::Play && here)
                step = ReplayClip(pending.since, aNow, here, m_port->Play(here->address, pending.clip.event));
            if (step == ClipReplay::Retry)
            {
                m_work.insert(aId);
                return;
            }
        }
        record.ordered.pop_front();
    }
    if (DiscardReplica(record.latest, record.animated))
        m_records.erase(aId);
}
} // namespace Coop
