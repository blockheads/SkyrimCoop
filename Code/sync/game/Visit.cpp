#include <game/Visit.h>
#include <utility>

namespace Coop
{
Visit::Visit(SteamPort& aSteam, GamePorts aPorts, LocalInstall aInstall)
    : m_room(aSteam), m_network(std::move(aPorts), std::move(aInstall), m_room)
{
}

Visit::~Visit()
{
    Close();
}

uint16_t Visit::Host(WorldId aWorld, Character aLocal, const WorldSave* apSaved)
{
    if (!m_network.Closed())
        return 0;
    const auto port = m_network.Host(aWorld, std::move(aLocal), apSaved);
    if (!port)
        return 0;
    if (m_room.Host(port))
        return port;
    Close();
    return 0;
}

bool Visit::Join(uint64_t aLobby)
{
    if (!m_network.Closed())
        return false;
    const auto port = m_network.OpenGuest();
    if (!port)
        return false;
    if (m_room.Join(aLobby, port))
        return true;
    Close();
    return false;
}

void Visit::Close()
{
    // Stop forwarding to the local port before ENet releases it.
    const auto reason = m_room.GetStatus().reason;
    if (m_room.GetStatus().state != SteamRoom::State::Idle)
        m_room.Stop();
    m_network.Close(reason);
}

bool Visit::Linked() const
{
    // A disconnected game's native copies can still be waiting for the main loop.
    return m_network.Connecting() || m_network.Playing();
}

void Visit::BetweenFrames()
{
    m_network.BetweenFrames();
    if (!Linked() && m_room.GetStatus().state != SteamRoom::State::Idle)
        m_room.Stop();
}

SteamRoom::Events Visit::Update(uint64_t aNow)
{
    if (!Linked())
    {
        if (m_room.GetStatus().state != SteamRoom::State::Idle)
            m_room.Stop();
        return m_room.Update(aNow);
    }

    auto events = m_room.Update(aNow);
    for (const auto& closed : events.closed)
        m_network.Lost(closed.port, closed.reason);
    if (m_room.Failed())
    {
        Close();
        return events;
    }
    if (events.opened && (!m_network.Connecting() || !m_network.Connect(events.opened->port)))
    {
        events.opened.reset();
        Close();
        return events;
    }

    // SteamRoom defers a close for one ENet pass with the original account mapping.
    m_network.Update(aNow);
    m_room.Flush();
    if (!Linked())
        m_room.Stop();
    return events;
}
} // namespace Coop
