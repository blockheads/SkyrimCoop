#include <Messages/MapMessages.h>
#include <maps/HostMap.h>

namespace Coop
{
void HostMap::Request(GameLoop, PlayerId aSender, const ActorFacts& aPlayer, const MapRequest& aEdit)
{
    const auto admission = DecideMapEdit(m_host, aSender, aPlayer, aEdit);
    if (admission != MapAdmission::Drop)
        m_pending.push_back({aSender, aEdit.change, admission});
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
    for (const auto& [sender, edit, admission] : m_pending)
    {
        // Answer refusals in the same order as accepted edits.
        const bool applied = admission == MapAdmission::Admit && aPort.Apply(edit);
        switch (DecideMapOutcome(m_host, sender, edit, applied, m_pin))
        {
        case MapOutcome::Nothing:
            break;
        case MapOutcome::RestoreHere:
            static_cast<void>(aPort.SetPin(m_pin->pin));
            break;
        case MapOutcome::RestoreSender:
            m_out.SendTo(sender, MessageFrom<NotifyMapChange>({true, m_pin->pin, {}}));
            break;
        case MapOutcome::Place:
            if (!edit.place)
                break;
            m_places[edit.place->reference] = *edit.place;
            m_out.Broadcast(MessageFrom<NotifyMapChange>({false, {}, {*edit.place}}), m_host);
            break;
        case MapOutcome::Pin:
            m_pin = edit;
            m_out.Broadcast(MessageFrom<NotifyMapChange>({true, edit.pin, {}}), m_host);
            break;
        }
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
