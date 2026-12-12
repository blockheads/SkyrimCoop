#pragma once
#include <functional>
#include <game/Game.h>
#include <game/GameInput.h>
#include <join/AdmissionTypes.h>
#include <network/Link.h>

namespace Coop
{
class SteamRoom;

// One link for the life of a room. Assignment and all subsequent reliable gameplay use the same channel.
class NetworkGame
{
  public:
    NetworkGame(GamePorts aPorts, LocalInstall aInstall, SteamRoom& aRoom);
    virtual ~NetworkGame();
    NetworkGame(const NetworkGame&) = delete;
    NetworkGame& operator=(const NetworkGame&) = delete;
    NetworkGame(NetworkGame&&) = delete;
    NetworkGame& operator=(NetworkGame&&) = delete;

    [[nodiscard]] uint16_t Host(WorldId aWorld, Character aLocal = {}, const WorldSave* apSaved = nullptr);
    [[nodiscard]] uint16_t OpenGuest();
    [[nodiscard]] bool Connect(uint16_t aPort);
    [[nodiscard]] const std::optional<Catalogue>& Offer() const
    {
        return m_offer;
    }
    [[nodiscard]] bool Choose(const Selection& aChoice);
    [[nodiscard]] std::shared_ptr<GameInput> Callbacks() const
    {
        return m_input;
    }

    void Update(uint64_t aNow);
    void BetweenFrames();
    void Close();
    void Lost(uint16_t aPort, std::string aReason);
    [[nodiscard]] const std::string& Problem() const
    {
        return m_problem;
    }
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
    [[nodiscard]] bool InParty() const;
    [[nodiscard]] bool HasGuests() const
    {
        return !m_server && !m_routes.empty();
    }
    [[nodiscard]] Net::WireTotals Totals() const
    {
        return m_link ? m_link->Totals() : Net::WireTotals{};
    }

  protected:
    using AccountLookup = std::function<uint64_t(uint16_t)>;
    NetworkGame(GamePorts aPorts, LocalInstall aInstall, AccountLookup aAccount);
    // A caller with an already shared world supplies the greeting and how to check it.
    struct LoadedWorld
    {
        std::string greeting;
        std::function<std::optional<Bag>(std::span<const uint8_t>)> match;
    };
    NetworkGame(GamePorts aPorts, LoadedWorld aLoaded, Bag aBag);
    virtual void Sent(bool, std::string_view)
    {
    }

  private:
    using Peer = Net::ConnectionId_t;
    struct Pending
    {
        uint64_t deadline{};
        uint64_t account{};
        std::optional<Selection> selected;
    };
    struct Route
    {
        PlayerId player{};
        Connection incoming;
    };
    bool Send(Peer aPeer, const std::string& aBytes, bool aReliable);
    [[nodiscard]] uint64_t Account(Peer aPeer) const;
    bool Start(Peer aPeer);
    bool Handshake(Peer aPeer, std::span<const uint8_t> aBytes, uint64_t aNow);
    bool OfferCharacters(Peer aPeer, Pending& aJoin);
    bool Admit(Peer aPeer, Pending& aJoin);
    bool Assign(Peer aPeer, PlayerId aPlayer);
    bool Welcome(Peer aPeer, std::span<const uint8_t> aData);
    bool Refuse(Peer aPeer, std::string aReason);
    void Drop(Peer aPeer);
    void Poll(uint64_t aNow);
    void Flush();
    void Fail(std::string aReason);
    bool Replacing();

    GamePorts m_ports;
    LocalInstall m_install;
    AccountLookup m_account;
    std::optional<LoadedWorld> m_loaded;
    std::optional<Catalogue> m_offer;
    std::string m_problem;
    Bag m_bag;
    bool m_resuming{};
    bool m_worldReplaced{};
    std::unique_ptr<Net::Link> m_link;
    std::unique_ptr<Game> m_game;
    std::shared_ptr<GameInput> m_input;
    Peer m_server{};
    uint32_t m_nextPlayer{2};
    std::map<Peer, Pending> m_waiting;
    std::map<Peer, Route> m_routes;
};
} // namespace Coop
