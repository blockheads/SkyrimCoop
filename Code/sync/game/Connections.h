#pragma once
#include <game/AdmissionWire.h>
#include <game/NetworkGame.h>
#include <map>
#include <variant>

namespace Coop
{
namespace Admission
{
inline constexpr PlayerId kHost{1};
inline constexpr uint64_t kHandshakeMs = 15000;
[[nodiscard]] ActorLife Body(PlayerId aPlayer);
[[nodiscard]] JoinFailure DescribeRefusal(const Payloads::Answer& aAnswer);
} // namespace Admission

struct NetworkGame::HostConnections
{
    struct Pending
    {
        uint64_t since{};
        uint64_t account{};
        Catalogue offered;
        std::optional<Selection> selected;
        bool queued{};
    };
    struct Admitted
    {
        PlayerId player{};
        Connection incoming;
    };
    NetworkGame& net;
    std::map<Peer, std::variant<Pending, Admitted>> connections;
    // Steam reports loss by port. A refused guest keeps this route until ENet delivers the refusal,
    // even if the game already dropped the seat.
    std::map<uint16_t, Peer> tunnels;
    uint32_t nextPlayer{2};
    bool held{};

    bool Start(Peer aPeer, uint64_t aNow);
    bool Receive(Peer aPeer, std::span<const uint8_t> aData, uint64_t aNow);
    void Advance(uint64_t aNow);
    void CloseRejected();
    void EndTunnel(Peer aPeer);
    [[nodiscard]] Peer Destination(PlayerId aPlayer) const;
    void Drop(Peer aPeer, uint32_t aCode = 0);
    void Close();

  private:
    [[nodiscard]] uint64_t Account(Peer aPeer) const;
    bool Offer(Peer aPeer, Pending& aJoin);
    bool Admit(Peer aPeer, Pending& aJoin);
    bool Refuse(Peer aPeer, Payloads::Refusal aReason, std::string aMismatch = {});
};

struct NetworkGame::GuestConnection
{
    NetworkGame& net;
    Peer host{};
    std::optional<Catalogue> offer;
    std::optional<GuestChoice> selected;
    std::optional<Connection> incoming;
    WorldId receiving{};
    std::optional<uint64_t> since;

    bool Start(Peer aPeer, uint64_t aNow);
    bool Receive(Peer aPeer, std::span<const uint8_t> aData, uint64_t aNow);
    void Advance(uint64_t aNow);
    [[nodiscard]] Peer Destination(PlayerId aPlayer) const;
    void Drop(Peer aPeer, uint32_t aCode = 0);
    void Close();
};

struct NetworkGame::Line
{
    std::unique_ptr<Net::Link> link;
    std::variant<HostConnections, GuestConnection> side;
};
} // namespace Coop
