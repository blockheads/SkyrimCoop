#include <Messages/MapMessages.h>
#include <core/Lookup.h>
#include <core/rules/Location.h>
#include <maps/HostMap.h>
#include <maps/PartyMap.h>
#include <maps/rules/Map.h>
#include <maps/rules/Markers.h>

namespace Coop
{
void PartyMap::Pick(std::optional<MapPoint> aPin, bool aAllowed)
{
    // A native edit can cross a control boundary between the menu callback and delivery.
    m_restorePin = !aAllowed || !m_session.AcceptingInput() || !ValidMapChange({{}, aPin});
    if (m_restorePin)
        m_pick.reset();
    else
        m_pick = MapChange{{}, aPin};
}

void PartyMap::Changed(uint32_t aReference)
{
    if (m_session.AcceptingInput())
        m_read.insert(aReference);
}

void PartyMap::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* edit = MessageAs<NotifyMapChange>(aNotice); edit && m_port && ValidMapChange(*edit))
        m_received.push_back(*edit);
}

void PartyMap::BetweenFrames(GameLoop aLoop, ActorLife aLocal, const PartyProfiles& aMembers, HostMap* apHost)
{
    // Read the completed native edit before applying any incoming change to that same marker.
    for (const auto id : m_read)
        if (const auto place = m_port->ReadMarker(id); place && ReportDiscovery(m_host == m_session.Local(), *place))
            m_session.Send(MessageFrom<RequestMapChange>({aLocal, {*place, {}}}));
    m_read.clear();
    if (m_pick)
    {
        m_session.Send(MessageFrom<RequestMapChange>({aLocal, *m_pick}));
        m_pick.reset();
    }
    if (apHost)
        apHost->BetweenFrames(aLoop, *m_port, m_restorePin);
    else if (m_restorePin)
        static_cast<void>(m_port->SetPin(m_confirmed));
    m_restorePin = false;
    for (const auto& edit : m_received)
        if (m_port->Apply(edit) && !edit.place)
            m_confirmed = edit.pin;
    m_received.clear();

    m_dirty = std::erase_if(m_markers, [&](const auto& aRow) {
        const auto* member = Find(aMembers, aRow.first);
        return !member || member->body != aRow.second.body;
    }) != 0;
    const auto here = aMembers.size() > 1 && m_movement ? m_movement->ReadPlayerPlace() : std::nullopt;
    const auto at = here ? Locate(*here, m_here ? &*m_here : nullptr) : std::nullopt;
    m_moved = m_here != at;
    m_here = at;
}

std::optional<Destination> PartyMap::Locate(const Location& aPlace, const Destination* apLast) const
{
    if (!ValidLocation(aPlace))
        return {};
    const auto space = apLast && apLast->place.cell == aPlace.cell ? std::optional{apLast->space}
                                                                   : m_port->Space(aPlace.cell);
    if (!space)
        return {};
    return Destination{*space, {aPlace.cell, aPlace.x, aPlace.y, aPlace.z}};
}

void PartyMap::Track(GameLoop, PlayerId aPlayer, const PartyProfile& aMember, const MotionState* apMotion)
{
    if (!ShowsPlayer(m_session.Local(), aPlayer))
        return;
    const auto* previous = Find(m_markers, aPlayer);
    std::optional<Location> shown;
    if (m_movement)
    {
        const auto seen = m_movement->ObserveController(m_session.World(), aMember.body);
        if (seen && seen->key.model && seen->key.world == m_session.World() && seen->key.body == aMember.body)
            shown = seen->place;
    }
    const auto place = MarkerLocation(aMember.body, aMember.alive, shown, apMotion, previous);
    if (!place)
        return;
    const auto at = Locate(*place, previous ? &previous->at : nullptr);
    if (!at)
        return;
    if (!m_moved && previous && previous->at == *at && previous->name == aMember.name)
        return;
    const bool local = m_here && SharesMap(*m_here, *at);
    const auto bearing = local ? CompassBearing(m_here->place, at->place) : std::nullopt;
    auto& marker = m_markers[aPlayer];
    if (marker.body == aMember.body && marker.at == *at && marker.name == aMember.name &&
        marker.localMap == local && marker.bearing == bearing)
        return;
    marker.body = aMember.body;
    if (marker.name != aMember.name)
        marker.name = aMember.name;
    marker.at = *at;
    marker.localMap = local;
    marker.bearing = bearing;
    m_dirty = true;
}

void PartyMap::Present(GameLoop)
{
    if (m_dirty)
        m_port->Show(m_markers);
}

void PartyMap::Shutdown(GameLoop)
{
    if (m_port)
        m_port->Clear();
    m_markers.clear();
    m_here.reset();
    m_received.clear();
    m_read.clear();
    m_pick.reset();
    m_confirmed.reset();
    m_restorePin = false;
}
} // namespace Coop
