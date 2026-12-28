#include <Messages/BodyMessages.h>
#include <Messages/ObjectMessages.h>
#include <Messages/WorldMessages.h>
#include <core/Lookup.h>
#include <world/HostObjects.h>
#include <world/WorldObjects.h>
#include <world/rules/Activation.h>
#include <world/rules/State.h>
#include <world/rules/Traps.h>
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

void WorldObjects::CellLoaded()
{
    for (const auto& [id, record] : m_records)
        if (record.waiting)
            m_work.insert(id);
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
            if (!apHost && move->player == aLocal)
                m_session.Send(MessageFrom<RequestNpcMove>(*move));
        }
        else if (apHost)
            apHost->Observe(aLoop, std::move(event));
        else if (const auto* write = std::get_if<GlobalWrite>(&event))
        {
            if (write->personal)
                m_personal.insert(write->form);
            else if (write->beastDelta != 0)
                m_session.Send(MessageFrom<RequestBeastPoints>({aLocal, write->form, write->beastDelta}));
            else if (m_globals.contains(write->form))
                m_written.insert(write->form);
        }
        else if (const auto* cell = std::get_if<LoadedCell>(&event))
            Appeared(cell->form);
        else if (const auto* lid = std::get_if<ObjectDirty>(&event))
            m_lids.insert(lid->form);
        else if (const auto* pull = std::get_if<PredictedPull>(&event))
            m_predicted.insert(Shared(pull->form));
        else if (auto* touch = std::get_if<TrapTouch>(&event))
        {
            touch->trap = Shared(touch->trap.form);
            if (touch->target == ActorLife{})
                touch->target = aLocal;
            if (ValidObject(touch->trap))
                m_session.Send(MessageFrom<RequestTrapTouch>(*touch));
        }
        else if (const auto* made = std::get_if<ObjectBirth>(&event))
        {
            m_madeHere.Placed();
            m_madeHere.Remember(made->address);
            m_created.erase(made->address.form);
        }
    }
}

void WorldObjects::OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow,
                            std::span<const ActionId> aUnlanded)
{
    if (!m_port)
        return;
    if (const auto* state = MessageAs<NotifyObjectState>(aNotice); state && ValidReport(*state))
    {
        if (state->rest != ActionId{})
        {
            if (!state->snap || state->rest != m_completed || !m_attached.erase(state->id))
                return;
            if (state->id.birth == ActionId{} && (state->fields & kRestRows))
                m_verify[state->id] = {{}, state->fields, state->recorded};
        }
        else
            m_verify.erase(state->id);
        if (state->used != ActionId{})
            m_used[state->id] = state->used;
        if (m_input->Hosting())
            return;
        if (state->snap || state->state.flags.deleted)
            m_predicted.erase(state->id);
        m_records[state->id].ordered.emplace_back(static_cast<const ObjectReport&>(*state));
        m_work.insert(state->id);
    }
    if (m_input->Hosting())
        return;
    if (const auto* track = MessageAs<NotifyBodyTrack>(aNotice))
    {
        // A model can become dynamic after an ordinary move was queued for it.
        const auto id = track->latest.id;
        if (id.life == LifeId{} && id.subject < SubjectId{0xff000000})
            if (auto* record = Find(m_records, ObjectId{static_cast<uint32_t>(id.subject)}))
            {
                record->waiting &= ~ObjectMove;
                record->latest.fields &= ~ObjectMove;
                for (auto& pending : record->ordered)
                    if (auto* row = std::get_if<ObjectReport>(&pending))
                        row->fields &= ~ObjectMove;
            }
        return;
    }
    if (const auto* visual = MessageAs<NotifyWorldVisual>(aNotice); visual && ValidVisual(*visual))
    {
        if (ClearsEffects(*visual))
        {
            // The host's clear ended everything it relayed before.
            m_visuals.clear();
            m_clears.push_back(ClearAfter(aUnlanded));
        }
        else
            m_visuals.push_back({*visual, aNow});
    }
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
        // A competing pull at the same lever also played here. A script clip has no player.
        const bool predicted = clip->playedBy != PlayerId{} && m_predicted.erase(clip->id) != 0;
        if (!predicted && clip->playedBy != m_session.Local())
        {
            record.ordered.emplace_back(PlayClip{*clip, aNow});
            m_work.insert(clip->id);
        }
    }
    if (const auto* grant = MessageAs<NotifyHarvest>(aNotice); grant && ValidObject(grant->id))
        m_grants.push_back(*grant);
    if (const auto* hit = MessageAs<NotifyTrapBlow>(aNotice); hit && AcceptBlow(*hit))
        m_hits.push_back(*hit);
    if (const auto* blast = MessageAs<NotifyScriptBlast>(aNotice); blast && AcceptBlast(*blast))
    {
        // No frame runs while this game loads: what it could no longer place goes now, not later.
        std::erase_if(m_blasts, [aNow](const ReceivedBlast& aOld) { return !BlastFresh(aOld.received, aNow); });
        m_blasts.push_back({*blast, aNow});
    }
}

void WorldObjects::Pick(const HarvestGrant& aGrant, ActorLife aPlayer)
{
    ObjectUse reply{aGrant.player, aGrant.id, ObjectVerb::Refused, aGrant.action};
    if (const auto before = Here(aGrant.id); before && CanPick(*before, aGrant, aPlayer))
    {
        static_cast<void>(m_port->Activate(before->address, aPlayer, true));
        if (const auto after = Here(aGrant.id); after && after->address == before->address && after->state.harvested)
            reply.verb = ObjectVerb::Harvested;
    }
    m_session.Send(MessageFrom<RequestObjectUse>(reply));
}

void WorldObjects::BetweenFrames(GameLoop, const CopyView& aView, uint64_t aNow, std::span<const ActionId> aUnlanded)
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
        if (const auto chest = Here(Shared(form)); chest && chest->kind == ObjectKind::Chest && !chest->state.open)
            m_input->Lid(form, false);
    m_lids.clear();
    for (const auto form : m_appeared)
        Wake(form, aView.local);
    m_initial = false;
    const auto batch = std::exchange(m_work, {});
    for (const auto id : batch)
        Present(id, aNow);
    while (!m_clears.empty() && ClearDue(m_clears.front(), aUnlanded))
    {
        m_clears.pop_front();
        m_port->ClearEffects();
        for (auto& showing : m_visuals)
            showing.shown = false;
    }
    // Visuals relayed after a clear wait for it.
    if (m_clears.empty())
        Visuals(aView, aNow);
    m_appeared.clear();
    for (const auto& grant : m_grants)
        Pick(grant, aView.local);
    m_grants.clear();
    for (const auto& hit : m_hits)
        if (hit.target == aView.local)
            if (const auto trap = Here(hit.trap))
                m_port->Hit(trap->address, hit);
    m_hits.clear();
    // Each game's own 13723 places it only where that game has the cell loaded.
    for (const auto& [blast, received] : m_blasts)
        if (BlastFresh(received, aNow))
            m_port->PlaceBlast(blast);
    m_blasts.clear();
}
} // namespace Coop
