#pragma once
#include <functional>
#include <game/Game.h>
#include <game/GameInput.h>
#include <join/AdmissionTypes.h>
#include <join/rules/JoinFailure.h>
#include <network/Link.h>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Coop
{
class SteamRoom;

// The packet belongs to the frame. Observers can keep its size and opcode, never the borrowed buffer.
struct PacketView
{
    uint64_t tick{}, peer{};
    bool incoming{}, request{};
    std::string_view bytes;
};

struct PlayerConnection
{
    PlayerId player{};
    std::string name;
    Net::ConnectionQuality quality;
    std::optional<int> steamPingMs;
};

// Assignment and all subsequent reliable gameplay use one ordered channel.
class NetworkGame final
{
  public:
    using AccountLookup = std::function<uint64_t(uint16_t)>;
    using PacketObserver = std::function<void(const PacketView&)>;
    NetworkGame(GamePorts aPorts, LocalInstall aInstall, uint64_t aLocalAccount, AccountLookup aAccount);
    NetworkGame(GamePorts aPorts, LocalInstall aInstall, SteamRoom& aRoom);
    ~NetworkGame();
    NetworkGame(const NetworkGame&) = delete;
    NetworkGame& operator=(const NetworkGame&) = delete;
    NetworkGame(NetworkGame&&) = delete;
    NetworkGame& operator=(NetworkGame&&) = delete;

    [[nodiscard]] uint16_t Host(WorldId aWorld, Character aLocal, const WorldSave* apSaved = nullptr);
    [[nodiscard]] bool Hosting() const;
    [[nodiscard]] bool Held() const;
    [[nodiscard]] bool HasGuests() const;
    // Call only once Skyrim has begun reverting the world. A refused load needs neither call.
    [[nodiscard]] bool HoldHost();
    [[nodiscard]] bool ResumeHost(WorldId aNext, const Character& aLocal, const WorldSave* apLoaded);
    [[nodiscard]] uint16_t OpenGuest();
    [[nodiscard]] bool Connect(uint16_t aPort);
    [[nodiscard]] const std::optional<Catalogue>& Offer() const;
    [[nodiscard]] bool Choose(const Selection& aChoice);

    // A voluntary exit lets ENet deliver the final character report while the transport is still open.
    void FinishGuest(uint64_t aNow);
    [[nodiscard]] bool Finishing() const
    {
        return m_finishing.has_value();
    }
    void Update(uint64_t aNow);
    void BetweenFrames();
    void Close(JoinFailure aFailure = {});
    void Close(std::string_view aProblem);
    void Lost(uint16_t aPort, std::string_view aReason);
    [[nodiscard]] std::shared_ptr<GameInput> Callbacks() const
    {
        return m_input;
    }
    // Retain both fields through teardown. Pass them to JoinFacts on the next panel refresh.
    [[nodiscard]] const std::string& Problem() const
    {
        return m_failure.message;
    }
    [[nodiscard]] JoinReason Reason() const
    {
        return m_failure.reason;
    }
    [[nodiscard]] bool Closed() const
    {
        return !m_line && !m_game;
    }
    [[nodiscard]] Game* Playing() const
    {
        return m_line ? m_game.get() : nullptr;
    }
    [[nodiscard]] bool Connecting() const
    {
        return m_line && !m_game;
    }
    [[nodiscard]] bool InParty() const;
    [[nodiscard]] Net::WireTotals Totals() const;
    // On demand only. ENet counts the queued reliable commands and Steam may query its sockets.
    [[nodiscard]] std::vector<PlayerConnection> Connections() const;

    // Session packets include encoded save chunks. Admission and local delivery bypass the observer.
    void ObservePackets(PacketObserver aObserver)
    {
        m_observer = std::move(aObserver);
    }

  private:
    using Peer = Net::ConnectionId_t;
    struct HostConnections;
    struct GuestConnection;
    struct Line;
    [[nodiscard]] bool Send(Peer aPeer, const std::string& aBytes, bool aReliable);
    void Deliver(Peer aPeer, uint64_t aNow, const Connection& aInbox, std::span<const uint8_t> aBytes);
    void Pump(auto& aSide, uint64_t aNow, bool aReplacing);
    bool Replacing();
    void RenewInput();
    void GateTravel();
    void Fail(JoinFailure aFailure);

    GamePorts m_ports;
    LocalInstall m_install;
    uint64_t m_localAccount{};
    AccountLookup m_account;
    SteamRoom* m_room{};
    PacketObserver m_observer;
    JoinFailure m_failure;
    std::optional<Bag> m_resumeBag;
    std::optional<uint64_t> m_finishing;
    std::unique_ptr<Line> m_line;
    std::unique_ptr<Game> m_game;
    std::shared_ptr<GameInput> m_input;
};
} // namespace Coop
