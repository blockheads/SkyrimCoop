#include <game/Visit.h>
#include <utility>

namespace Coop
{
Visit::Visit(SteamPort& aSteam, GamePorts aPorts, LocalInstall aInstall)
    : m_room(aSteam), m_network(aPorts, std::move(aInstall), m_room)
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
    m_problem.clear();
    const auto port = m_network.Host(aWorld, std::move(aLocal), apSaved);
    if (!port)
        m_problem = "Could not host this game. Load a character and try again.";
    else if (m_room.Host(port))
        return port;
    else
        Fail(m_room.GetStatus().reason);
    return 0;
}

bool Visit::Join(uint64_t aLobby)
{
    if (!m_network.Closed())
        return false;
    m_problem.clear();
    if (m_room.Join(aLobby, m_network.OpenGuest()))
        return true;
    Fail(m_room.GetStatus().reason);
    return false;
}

void Visit::Close()
{
    // Stop forwarding to the local port before ENet releases it.
    if (m_room.GetStatus().state != SteamRoom::State::Idle)
        m_room.Stop();
    if (Linked())
        m_network.Close();
}

void Visit::Fail(std::string aReason)
{
    m_problem = std::move(aReason);
    Close();
}

bool Visit::Linked() const
{
    // A disconnected game's native copies can still be waiting for the main loop.
    return m_network.Connecting() || m_network.Playing();
}

std::string_view Visit::Notification() const
{
    if (m_room.GetStatus().state == SteamRoom::State::Hosting)
        return m_network.Problem();
    return {};
}

SteamRoom::Events Visit::Frame(uint64_t aNow)
{
    BetweenFrames();
    return Update(aNow);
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
        Fail(m_room.GetStatus().reason);
        return events;
    }
    if (events.opened && (!m_network.Connecting() || !m_network.Connect(events.opened->port)))
    {
        events.opened.reset();
        Fail("Could not connect to the host through Steam. Ask for another invite.");
        return events;
    }

    // SteamRoom defers a close for one ENet pass with the original account mapping.
    m_network.Update(aNow);
    m_room.Flush();
    if (!Linked())
    {
        if (m_room.GetStatus().state != SteamRoom::State::Hosting)
            m_problem = m_network.Problem();
        m_room.Stop();
    }
    return events;
}
} // namespace Coop
