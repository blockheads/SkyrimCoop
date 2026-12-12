#pragma once
#include <array>
#include <game/Game.h>
#include <network/Link.h>
#include <plugin/Play/GameInput.h>

namespace Coop
{
// Direct connections between already loaded games on the same machine. Steam and native save
// installation have a different admission step. All admitted players use Game and its inbox.
class LocalSession
{
  public:
    LocalSession(GamePorts aPorts, std::string aLoadOrder, Bag aBag);
    ~LocalSession();
    LocalSession(LocalSession&&) = delete;
    LocalSession& operator=(LocalSession&&) = delete;
    LocalSession(const LocalSession&) = delete;
    LocalSession& operator=(const LocalSession&) = delete;

    [[nodiscard]] uint16_t Host(WorldId aWorld);
    [[nodiscard]] bool Connect(uint16_t aPort);
    [[nodiscard]] std::shared_ptr<GameInput> Callbacks() const
    {
        return m_input;
    }
    void Update(uint64_t aNow);
    void BetweenFrames();
    void Close();
    [[nodiscard]] bool Closed() const
    {
        return !m_link && !m_game;
    }

    [[nodiscard]] Game* Playing() const
    {
        return m_link ? m_game.get() : nullptr;
    }
    [[nodiscard]] bool Connecting() const
    {
        return m_link && !m_game;
    }
    [[nodiscard]] std::map<std::string, uint64_t> SentBytes() const;
    [[nodiscard]] Net::WireTotals Totals() const
    {
        return m_link ? m_link->Totals() : Net::WireTotals{};
    }

  private:
    using Peer = Net::ConnectionId_t;
    struct Route
    {
        PlayerId player{};
        Connection incoming;
    };
    bool Send(Peer aPeer, const std::string& aBytes, bool aReliable);
    bool Admit(Peer aPeer, std::span<const uint8_t> aData);
    bool Welcome(Peer aPeer, std::span<const uint8_t> aData);
    void Drop(Peer aPeer);
    void Poll(uint64_t aNow);
    void Flush();

    std::array<uint64_t, 256> m_sent{};
    GamePorts m_ports;
    std::string m_loadOrder;
    Bag m_bag;
    bool m_resuming{};
    bool m_worldReplaced{};
    std::unique_ptr<Net::Link> m_link;
    std::unique_ptr<Game> m_game;
    std::shared_ptr<GameInput> m_input;
    Peer m_server{};
    uint32_t m_nextPlayer{2};
    std::map<Peer, uint64_t> m_waiting;
    std::map<Peer, Route> m_routes;
};
} // namespace Coop
