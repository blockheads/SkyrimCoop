#include <Messages/ObjectMessages.h>
#include <core/Lookup.h>
#include <utility>
#include <world/HostObjects.h>
#include <world/WorldObjects.h>
#include <world/rules/Console.h>

namespace Coop
{
bool WorldInput::PlaceMarker(MarkerStack aStack, ActorLife aPlayer, uint32_t aBase)
{
    const std::lock_guard lock(m_lock);
    if (m_host || m_closed || !aStack.instance || !aBase || aBase >= 0xff000000 || (m_marker.ticket && !m_form))
        return false;
    if (++m_ticket == 0)
        ++m_ticket;
    m_marker = {aStack, aPlayer, m_ticket, aBase};
    m_form = 0;
    m_waiting = true;
    return true;
}

std::optional<MarkerRequest> WorldInput::WaitingMarker()
{
    if (!m_waiting)
        return {};
    const std::lock_guard lock(m_lock);
    if (!m_marker.ticket || m_form)
        return {};
    return m_marker;
}

void WorldInput::ReturnedMarker(uint32_t aForm)
{
    const std::lock_guard lock(m_lock);
    m_waiting = false;
    m_form = aForm;
    if (!aForm)
        m_marker = {};
}

std::optional<MarkerRequest> WorldInput::CloseMarkers()
{
    const std::lock_guard lock(m_lock);
    m_closed = true;
    m_waiting = false;
    const auto marker = std::exchange(m_marker, {});
    if (marker.ticket && !m_form)
        return marker;
    return {};
}

bool WorldInput::HideMarker(MarkerStack aStack, uint32_t aForm)
{
    WorldCommand hide;
    {
        const std::lock_guard lock(m_lock);
        if (!aForm || m_closed || m_marker.stack != aStack || m_form != aForm)
            return false;
        hide = {m_marker.player, WorldOp::HideMarker, m_marker.base, 1, m_marker.ticket};
        m_marker = {};
        m_form = 0;
    }
    m_events.Post(hide);
    return true;
}

void WorldObjects::Markers(ActorLife aPlayer, uint64_t aNow)
{
    const auto wait = m_input->WaitingMarker();
    if (!wait)
        return;
    if (!m_sent && wait->player == aPlayer)
    {
        m_sent = aNow;
        const WorldCommand order{aPlayer, WorldOp::PlaceMarker, wait->base, 1, wait->ticket};
        m_session.Send(MessageFrom<RequestWorldCommand>(order));
        return;
    }
    ObjectAddress result;
    if (wait->player == aPlayer && m_sent && WaitForMarker(*m_sent, aNow))
    {
        if (!m_answer)
            return;
        if (m_answer->id.birth != ActionId{})
        {
            const auto replica = Here(m_answer->id);
            if (!replica)
                return;
            if (replica->base == wait->base && !replica->state.flags.deleted)
                result = replica->address;
        }
    }
    if (!result.form && wait->player == aPlayer)
    {
        const WorldCommand stop{aPlayer, WorldOp::HideMarker, wait->base, 1, wait->ticket};
        m_session.Send(MessageFrom<RequestWorldCommand>(stop));
    }
    m_sent.reset();
    m_answer.reset();
    m_input->ReturnedMarker(result.form);
    m_port->Answer(wait->stack, result);
}

void HostObjects::Marker(WorldPort& aPort, PlayerId aPlayer, const WorldCommand& aCommand)
{
    const auto player = aCommand.player;
    const auto* old = Find(m_markers, player.actor);
    if (old && old->player == player && old->ticket >= aCommand.ticket)
    {
        if (old->ticket != aCommand.ticket || aCommand.op != WorldOp::HideMarker || old->id.birth == ActionId{})
            return;
        const auto id = old->id;
        const auto object = Read(aPort, id);
        if (!object || object->base != aCommand.form || object->state.flags.deleted || object->state.flags.disabled)
            return;
        ObjectReport hide{id, object->base, {}, ObjectFlags, object->state};
        hide.state.flags.disabled = true;
        aPort.Apply(object->address, hide, {ObjectFlags});
        Capture(aPort, {id.form, ObjectFlags});
        return;
    }
    if (aCommand.op != WorldOp::PlaceMarker || aPlayer == m_here)
        return;
    // Never multiply an unfinished guest's markers, even for a stream of distinct tickets.
    if (old && old->player == player && old->id.birth != ActionId{})
        if (const auto* previous = Find(m_records, old->id.form);
            previous && previous->latest.id == old->id && !previous->latest.state.flags.disabled &&
            !previous->latest.state.flags.deleted)
            return;
    MarkerAnswer answer{player, aCommand.ticket};
    if (const auto pose = aPort.MarkerPose(player, aCommand.form))
    {
        ObjectReport marker;
        marker.base = aCommand.form;
        marker.state.pose = *pose;
        if (const auto address = aPort.Create(marker))
        {
            Create(aPort, *address);
            if (const auto* record = Find(m_records, address->form); record && record->address == *address)
                answer.id = record->latest.id;
        }
    }
    m_markers[player.actor] = answer;
    m_out.SendTo(aPlayer, MessageFrom<NotifyMarkerAnswer>(answer));
}
} // namespace Coop
