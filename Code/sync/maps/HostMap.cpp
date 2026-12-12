#include <Messages/MapMessages.h>
#include <maps/HostMap.h>
#include <maps/rules/Map.h>

namespace Coop
{
void HostMap::Request(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, const MapRequest& aEdit)
{
    const bool admitted = AdmitMapEdit(m_host, aSender, aPlayer, aEdit);
    if (admitted || !aEdit.change.place)
        m_pending.push_back({aSender, aEdit.change, admitted});
}

void HostMap::BetweenFrames(GameLoop, MapPort& aPort, bool aRestorePin)
{
    if (!m_pin)
    {
        // Skyrim can already have a waypoint when hosting starts. A clear is also a snapshot.
        m_pin = MapChange{{}, aPort.Pin()};
        m_out.Broadcast(MessageFrom<NotifyMapChange>({true, m_pin->pin, {}}), m_host);
    }
    if (aRestorePin)
        static_cast<void>(aPort.SetPin(m_pin->pin));
    for (const auto& [sender, edit, admitted] : m_pending)
    {
        // The picker already ran Skyrim's call. Answer refusals in the same order as accepted edits.
        if (!admitted || !aPort.Apply(edit))
        {
            if (!edit.place)
            {
                if (sender == m_host)
                    static_cast<void>(aPort.SetPin(m_pin->pin));
                else
                    m_out.SendTo(sender, MessageFrom<NotifyMapChange>({true, m_pin->pin, {}}));
            }
            continue;
        }
        if (edit.place)
            m_places[edit.place->reference] = *edit.place;
        else
        {
            // A local repeat can still supersede another pick. Compare in host receipt order only.
            if (m_pin == edit)
                continue;
            m_pin = edit;
        }
        const auto page = edit.place ? MapPage{false, {}, {*edit.place}} : MapPage{true, edit.pin, {}};
        m_out.Broadcast(MessageFrom<NotifyMapChange>(page), m_host);
    }
    m_pending.clear();
}

void HostMap::Snapshot(GameLoop, PlayerId aPlayer)
{
    if (aPlayer == m_host || !m_pin)
        return;
    // The transferred ESS carries the baseline. Include every site touched since this world opened,
    // including edits ordered between taking the save and admitting the guest.
    MapPage page{true, m_pin->pin, {}};
    for (const auto& [id, place] : m_places)
    {
        if (page.places.size() == MapPage::kPlaces)
        {
            m_out.SendTo(aPlayer, MessageFrom<NotifyMapChange>(page));
            page = {};
        }
        page.places.push_back(place);
    }
    m_out.SendTo(aPlayer, MessageFrom<NotifyMapChange>(page));
}
} // namespace Coop
