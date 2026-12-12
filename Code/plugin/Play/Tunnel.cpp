#include <plugin/Play/Tunnel.h>

#include <algorithm>
#include <array>
#include <utility>

namespace Coop
{
Tunnel::~Tunnel()
{
    Close();
}

bool Tunnel::Open(SteamPort::Connection aConnection, SteamPort::SteamId aAccount, uint16_t aEnetPort) noexcept
{
    if (m_connection || !aConnection || !aAccount || !aEnetPort ||
        m_steam.GetConnectionInfo(aConnection).Peer != aAccount || !m_port.Open())
        return false;
    m_connection = aConnection;
    m_account = aAccount;
    m_enetPort = aEnetPort;
    return true;
}

void Tunnel::Close() noexcept
{
    m_port.Close();
    m_pending.clear();
    m_next = 0;
    m_enetPort = 0;
    const auto handle = std::exchange(m_connection, 0);
    const auto account = std::exchange(m_account, 0);
    if (handle)
    {
        const auto current = m_steam.GetConnectionInfo(handle).Peer;
        if (!current || current == account)
            m_steam.Close(handle);
    }
}

bool Tunnel::Forward(SteamPort::Connection aConnection, std::span<const uint8_t> aMessage) noexcept
{
    if (!m_connection || aConnection != m_connection || aMessage.size() < 2 ||
        aMessage.size() > ENET_PROTOCOL_MAXIMUM_MTU + 1 || aMessage.front() != kDatagram ||
        m_steam.GetConnectionInfo(m_connection).Peer != m_account)
        return false;
    const auto data = aMessage.subspan(1);
    return m_port.SendTo(m_enetPort, data.data(), data.size());
}

bool Tunnel::Poll() noexcept
{
    if (!m_connection || m_steam.GetConnectionInfo(m_connection).Peer != m_account)
    {
        Close();
        return false;
    }
    if (m_next == m_pending.size())
    {
        m_pending = m_port.Receive();
        m_next = 0;
    }

    constexpr size_t budget = 256;
    const auto count = std::min(budget, m_pending.size() - m_next);
    if (!count)
        return true;
    std::array<uint8_t, ENET_PROTOCOL_MAXIMUM_MTU + 1> frame{kDatagram};
    for (const auto& packet : std::span(m_pending).subspan(m_next, count))
    {
        if (packet.From != m_enetPort || packet.Data.empty() || packet.Data.size() > ENET_PROTOCOL_MAXIMUM_MTU)
            continue;
        std::ranges::copy(packet.Data, std::span(frame).subspan(1).begin());
        // ENet already sequences and retransmits its reliable packets.
        (void)m_steam.Send(m_connection, frame.data(), packet.Data.size() + 1, false);
    }
    m_next += count;
    return true;
}
} // namespace Coop
