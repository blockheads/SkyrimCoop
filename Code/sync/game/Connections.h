#pragma once
#include <Messages/AdmissionMessages.h>
#include <Wire/Archive.h>
#include <game/NetworkGame.h>
#include <variant>

namespace Coop
{
namespace Admission
{
inline constexpr PlayerId kHost{1};
inline constexpr uint64_t kHandshakeMs = 15000;
[[nodiscard]] ActorLife Body(PlayerId aPlayer);
[[nodiscard]] JoinFailure DescribeRefusal(const Payloads::Answer& aAnswer);

[[nodiscard]] inline bool Read(std::span<const uint8_t> aData, auto& aMessage)
{
    if (aData.size() > size_t{8} * 1024 * 1024)
        return false;
    Wire::Buffer::Reader reader(aData);
    Wire::Read(reader, aMessage);
    return !reader.Failed() && reader.BitsLeft() < 8 && aMessage.version == kProtocol;
}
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
    uint32_t nextPlayer{2};
    bool held{};

    bool Start(Peer aPeer, uint64_t aNow);
    bool Receive(Peer aPeer, std::span<const uint8_t> aData, uint64_t aNow);
    void Advance(uint64_t aNow);
    void CloseRejected();
    [[nodiscard]] Peer Destination(PlayerId aPlayer) const;
    void Drop(Peer aPeer);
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
    WorldId selected{};
    std::optional<Connection> incoming;
    std::optional<uint64_t> since;

    bool Start(Peer aPeer, uint64_t aNow);
    bool Receive(Peer aPeer, std::span<const uint8_t> aData, uint64_t aNow);
    void Advance(uint64_t aNow);
    [[nodiscard]] Peer Destination(PlayerId aPlayer) const;
    void Drop(Peer aPeer);
    void Close();
};

struct NetworkGame::Line
{
    std::unique_ptr<Net::Link> link;
    std::variant<HostConnections, GuestConnection> side;
};
} // namespace Coop
