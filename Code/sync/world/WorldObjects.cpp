#include <Messages/BodyMessages.h>
#include <Messages/ObjectMessages.h>
#include <Messages/WorldMessages.h>
#include <core/Lookup.h>
#include <world/HostObjects.h>
#include <world/WorldObjects.h>
#include <world/rules/Activation.h>
#include <world/rules/NpcMove.h>
#include <world/rules/Presentation.h>
#include <world/rules/Traps.h>
#include <world/rules/Variables.h>
#include <world/rules/Visuals.h>

namespace Coop
{
ObjectId WorldObjects::Shared(uint32_t aForm) const
{
    if (const auto* known = Find(m_created, aForm))
        return *known;
    return {aForm};
}

std::optional<ObjectFacts> WorldObjects::Here(ObjectId aId) const
{
    if (aId.birth == ActionId{})
        return m_port->Inspect(aId.form);
    const auto* known = Find(m_records, aId);
    if (!known || !known->address)
        return {};
    const auto here = m_port->Inspect(known->address->form);
    if (!here || here->address != *known->address)
        return {};
    return here;
}

std::optional<ObjectAddress> WorldObjects::ReplicaOf(ObjectId aId) const
{
    const auto* record = Find(m_records, aId);
    return record ? record->address : std::nullopt;
}

void WorldObjects::Appeared(uint32_t aForm)
{
    if (m_port)
        m_appeared.insert(aForm);
}

void WorldObjects::Update(GameLoop aLoop, HostObjects* apHost, ActorLife aLocal)
{
    auto events = m_input->Drain();
    if (!m_port || !m_session.AcceptingInput())
        return;
    if (apHost)
    {
        for (const auto form : m_appeared)
            apHost->Appeared(aLoop, form);
        m_appeared.clear();
    }
    for (auto& event : events)
    {
        if (auto* use = std::get_if<ObjectUse>(&event))
        {
            use->id = apHost ? apHost->Id(use->id.form) : Shared(use->id.form);
            use->player = aLocal;
            if (const auto* seen = Find(m_used, use->id))
                use->seen = *seen;
            if (ValidObject(use->id))
                m_session.Send(MessageFrom<RequestObjectUse>(*use));
        }
        else if (auto* command = std::get_if<WorldCommand>(&event))
        {
            command->player = aLocal;
            m_session.Send(MessageFrom<RequestWorldCommand>(*command));
        }
        else if (const auto* move = std::get_if<NpcMove>(&event))
        {
            if (SubmitNpcMove(apHost != nullptr, aLocal, *move))
                m_session.Send(MessageFrom<RequestNpcMove>(*move));
        }
        else if (apHost)
            apHost->Observe(aLoop, std::move(event));
        else if (const auto* write = std::get_if<GlobalWrite>(&event))
        {
            const auto step = RouteGlobal(*write, false, m_globals.contains(write->form));
            if (step == GlobalAction::Personal)
                m_personal.insert(write->form);
            else if (step == GlobalAction::Points)
                m_session.Send(MessageFrom<RequestBeastPoints>({aLocal, write->form, write->beastDelta}));
            else if (step == GlobalAction::Refresh)
                m_written.insert(write->form);
        }
        else if (const auto* cell = std::get_if<LoadedCell>(&event))
            Appeared(cell->form);
        else if (const auto* lid = std::get_if<ObjectDirty>(&event))
            m_lids.insert(lid->form);
        else if (const auto* pull = std::get_if<PredictedPull>(&event))
            m_predicted.insert(Shared(pull->form));
        else if (const auto* touch = std::get_if<TrapTouch>(&event))
        {
            if (const auto local = LocalTouch(*touch, aLocal, Shared(touch->trap.form)))
                m_session.Send(MessageFrom<RequestTrapTouch>(*local));
        }
        else if (const auto* made = std::get_if<ObjectBirth>(&event))
        {
            m_madeHere.Placed();
            m_madeHere.Remember(made->address);
            m_created.erase(made->address.form);
        }
    }
}

void WorldObjects::OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow)
{
    if (!m_port)
        return;
    if (const auto* state = MessageAs<NotifyObjectState>(aNotice))
    {
        const auto receipt = ReceiveObject(*state, m_completed, m_attached.contains(state->id), m_input->Hosting());
        if (!receipt.accept)
            return;
        if (receipt.consume)
            m_attached.erase(state->id);
        if (receipt.verify)
            m_verify[state->id] = *receipt.verify;
        if (receipt.cancel)
            m_verify.erase(state->id);
        if (receipt.rememberUse)
            m_used[state->id] = state->used;
        if (!receipt.queue)
            return;
        if (receipt.clearPrediction)
            m_predicted.erase(state->id);
        m_records[state->id].ordered.emplace_back(static_cast<const ObjectReport&>(*state));
        m_work.insert(state->id);
    }
    if (m_input->Hosting())
        return;
    if (const auto* track = MessageAs<NotifyBodyTrack>(aNotice))
    {
        if (const auto id = TrackedPlacement(track->latest.id))
            if (auto* record = Find(m_records, *id))
            {
                record->waiting = TrackedFields(record->waiting);
                record->latest.fields = TrackedFields(record->latest.fields);
                for (auto& pending : record->ordered)
                    if (auto* row = std::get_if<ObjectReport>(&pending))
                        row->fields = TrackedFields(row->fields);
            }
        return;
    }
    if (const auto* visual = MessageAs<NotifyWorldVisual>(aNotice); visual && ValidVisual(*visual))
        m_visuals.push_back({*visual, aNow});
    if (const auto* changes = MessageAs<NotifyGlobals>(aNotice))
        for (const auto& value : changes->Values)
        {
            if (value.Id.BaseId > 0xffffff || value.Id.ModId >= 0xff)
                continue;
            const auto form = (value.Id.ModId << 24) | value.Id.BaseId;
            m_globals[form] = value.Value;
            m_written.insert(form);
        }
    if (const auto* clip = MessageAs<NotifyObjectClip>(aNotice); clip && ValidObject(clip->id) && SendClip(clip->event))
    {
        auto& record = m_records[clip->id];
        record.animated = true;
        const auto receipt = ReceiveClip(*clip, m_session.Local(), m_predicted.contains(clip->id));
        if (receipt.consume)
            m_predicted.erase(clip->id);
        if (receipt.queue)
        {
            record.ordered.emplace_back(PlayClip{*clip, aNow});
            m_work.insert(clip->id);
        }
    }
    if (const auto* grant = MessageAs<NotifyHarvest>(aNotice); grant && ValidObject(grant->id))
        m_grants.push_back(*grant);
    if (const auto* hit = MessageAs<NotifyTrapBlow>(aNotice); hit && AcceptBlow(*hit))
        m_hits.push_back(*hit);
}

void WorldObjects::Pick(const HarvestGrant& aGrant, ActorLife aPlayer)
{
    ObjectUse reply{aGrant.player, aGrant.id, ObjectVerb::Refused, aGrant.action};
    if (const auto before = Here(aGrant.id); before && CanPick(*before, aGrant, aPlayer))
    {
        static_cast<void>(m_port->Activate(before->address, aPlayer, true));
        reply.verb = AfterHarvest(*before, Here(aGrant.id));
    }
    m_session.Send(MessageFrom<RequestObjectUse>(reply));
}

void WorldObjects::BetweenFrames(GameLoop, const CopyView& aView, uint64_t aNow)
{
    if (!m_port || m_input->Hosting() || !m_session.AcceptingInput())
        return;
    m_madeHere.Check(*m_port, [](ObjectAddress) {});
    Variables();
    VerifyRest(aNow);
    if (m_initial)
        for (const auto form : m_port->Attached(ObjectScan::PosesAndAccess))
            m_appeared.insert(form);
    // OpenOrClose can remove the open-state flag when the player's menu closes.
    for (const auto form : m_lids)
        if (ReportClosedLid(Here(Shared(form))))
            m_input->Lid(form, false);
    m_lids.clear();
    for (const auto form : m_appeared)
        Wake(form, aView.local);
    m_initial = false;
    const auto batch = std::exchange(m_work, {});
    for (const auto id : batch)
        Present(id, aNow);
    Visuals(aView, aNow);
    m_appeared.clear();
    for (const auto& grant : m_grants)
        Pick(grant, aView.local);
    m_grants.clear();
    for (const auto& hit : m_hits)
        if (LocalBlow(hit, aView.local))
            if (const auto trap = Here(hit.trap))
                m_port->Hit(trap->address, hit);
    m_hits.clear();
}
} // namespace Coop
