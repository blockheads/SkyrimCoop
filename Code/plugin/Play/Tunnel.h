#pragma once

#include <NoCopyMove.h>
#include <join/SteamPort.h>
#include <network/LoopbackPort.h>
#include <span>
#include <vector>

namespace Coop
{
// The session dispatches Steam messages so control traffic never competes with a second reader.
class Tunnel
{
  public:
    static constexpr uint8_t kDatagram = 1;
    explicit Tunnel(SteamPort& aSteam) noexcept : m_steam(aSteam)
    {
    }
    ~Tunnel();
    NO_COPY_MOVE(Tunnel);

    // Takes ownership of the connected handle only on success. Both ENet ends bind before opening.
    [[nodiscard]] bool Open(SteamPort::Connection aConnection, SteamPort::SteamId aAccount,
                            uint16_t aEnetPort) noexcept;
    void Close() noexcept;
    [[nodiscard]] uint16_t Port() const noexcept
    {
        return m_port.Port();
    }
    [[nodiscard]] SteamPort::SteamId Account() const noexcept
    {
        return m_account;
    }

    // Steam to ENet, including the kind byte. Call before closing a connection with final data.
    [[nodiscard]] bool Forward(SteamPort::Connection aConnection, std::span<const uint8_t> aMessage) noexcept;
    // ENet to Steam. A failed identity check ends the tunnel. Packet loss is ENet's to recover.
    [[nodiscard]] bool Poll() noexcept;

  private:
    SteamPort& m_steam;
    Net::LoopbackPort m_port;
    SteamPort::Connection m_connection{};
    SteamPort::SteamId m_account{};
    uint16_t m_enetPort{};
    std::vector<Net::LoopbackPort::Datagram> m_pending;
    size_t m_next{};
};
} // namespace Coop
