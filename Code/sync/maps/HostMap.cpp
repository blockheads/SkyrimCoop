#include <Messages/MapMessages.h>
#include <maps/HostMap.h>
#include <maps/rules/Map.h>

namespace Coop
{
void HostMap::Request(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, const MapRequest& aEdit)
{
    if (AdmitMapEdit(m_host, aSender, aPlayer, aEdit))
        m_pending.push_back(aEdit.change);
}

void HostMap::BetweenFrames(GameLoop, MapPort& aPort)
{
    if (!m_pin)
    {
        // Skyrim can already have a waypoint when hosting starts. A clear is also a snapshot.
        m_pin = MapChange{{}, aPort.Pin()};
        m_out.Broadcast(MessageFrom<NotifyMapChange>(*m_pin), m_host);
    }
    for (const auto& edit : m_pending)
    {
        // Resolve against the host's actual world before sharing. A fabricated number cannot become a marker.
        if (!aPort.Apply(edit))
            continue;
        if (edit.place)
            m_places[edit.place->reference] = *edit.place;
        else
            m_pin = edit;
        // Even a repeated pick can supersede a concurrent pick visible on another game.
        m_out.Broadcast(MessageFrom<NotifyMapChange>(edit), m_host);
    }
    m_pending.clear();
}

void HostMap::Snapshot(GameLoop, PlayerId aPlayer)
{
    if (aPlayer == m_host)
        return;
    if (m_pin)
        m_out.SendTo(aPlayer, MessageFrom<NotifyMapChange>(*m_pin));
    // The transferred ESS carries the baseline. Include every site touched since this world opened,
    // including edits ordered between taking the save and admitting the guest.
    for (const auto& [id, place] : m_places)
        m_out.SendTo(aPlayer, MessageFrom<NotifyMapChange>({place, {}}));
}
} // namespace Coop
