#include "MemoryLine.h"

#include <NoCopyMove.h>

#include <algorithm>
#include <array>
#include <map>
#include <optional>
#include <random>
#include <vector>

namespace GameTest
{
namespace
{
using Net::ConnectionId_t;
using Net::LinkEvent;
using Ms = std::chrono::duration<double, std::milli>;

GameClock::Point s_now{std::chrono::seconds(1000)}; // a session tick of 0 means "not synchronized"
bool s_on = false;

GameClock::Point Now() noexcept
{
    return s_now;
}

GameClock::Point::duration ToDuration(double aMs) noexcept
{
    return std::chrono::duration_cast<GameClock::Point::duration>(Ms(aMs));
}

// enet gives up on a peer that never answers after 5 s (ENET_PEER_TIMEOUT_MINIMUM).
constexpr double kTimeoutMs = 5000.0;

struct Message
{
    GameClock::Point Due;
    uint64_t Order{}; // ties on Due: in the order sent
    LinkEvent::Kind Kind{};
    std::vector<uint8_t> Data;
    uint32_t Code{};
    bool Reliable{};
    bool Later{}; // a disconnect its sender waits on: acked once this side takes it
};

// One way of a connection. Reliable messages arrive in order, each resent after a lost try (a round trip later);
// unreliable ones may be lost, or overtaken and then dropped, as enet sequences them.
struct Way
{
    std::vector<Message> InFlight;
    GameClock::Point LastReliable;
    uint64_t NextOrder{};
    uint64_t LastUnreliable{};
    bool Gone{}; // its receiver left: nothing more is queued
};

constexpr int kTries = 10; // a reliable message's sends before enet gives up

struct Pipe // NOLINT(bugprone-random-generator-seed): Open seeds Random with the line's seed
{
    Way ToServer, ToClient;
    size_t Slot{};          // the client's enet peer it holds
    uint16_t Port{};        // the host's
    bool Verified{};        // the client took its connect: the peer has the host's session (outgoingPeerID) since
    NetConditions Conditions;
    std::mt19937 Random; // seeded with the line's seed in Open

    void Queue(Way& aWay, LinkEvent::Kind aKind, const void* apData, uint32_t aSize, uint32_t aCode, bool aReliable)
    {
        if (aWay.Gone)
            return;
        auto due = s_now + ToDuration(Conditions.DelayMs + Jitter());
        if (!aReliable && Lost())
            return;
        if (aReliable)
        {
            int tries = 0;
            for (; tries < kTries && Lost(); ++tries)
                due += ToDuration(2.0 * Conditions.DelayMs + Jitter());
            // Every try lost: enet gives the connection up, on both sides.
            if (tries == kTries)
            {
                for (Way* pWay : {&ToServer, &ToClient})
                    if (!pWay->Gone)
                    {
                        pWay->InFlight.push_back({due, pWay->NextOrder++, LinkEvent::Kind::kTimeout, {}, 0, true});
                        pWay->Gone = true;
                    }
                return;
            }
            due = std::max(due, aWay.LastReliable);
            aWay.LastReliable = due;
        }
        const auto* cpBytes = static_cast<const uint8_t*>(apData);
        aWay.InFlight.push_back({due, aWay.NextOrder++, aKind, {cpBytes, cpBytes + aSize}, aCode, aReliable});
    }

    double Jitter()
    {
        return Conditions.JitterMs ? std::uniform_int_distribution<int>(0, Conditions.JitterMs)(Random) : 0;
    }
    bool Lost()
    {
        return Conditions.LossPercent && std::uniform_int_distribution<int>(0, 99)(Random) < Conditions.LossPercent;
    }
};

// The earliest message due on aWay, taken out; false when none is due yet.
bool TakeDue(Way& aWay, Message& aOut)
{
    while (true)
    {
        const auto it = std::ranges::min_element(aWay.InFlight, [](const Message& acA, const Message& acB) {
            return acA.Due != acB.Due ? acA.Due < acB.Due : acA.Order < acB.Order;
        });
        if (it == aWay.InFlight.end() || it->Due > s_now)
            return false;
        aOut = std::move(*it);
        aWay.InFlight.erase(it);
        if (aOut.Reliable)
            return true;
        if (aOut.Order < aWay.LastUnreliable)
            continue; // a newer one came first
        aWay.LastUnreliable = aOut.Order;
        return true;
    }
}

NetConditions s_nextConditions;
uint32_t s_nextSeed = 1;

struct MemoryLink;
std::map<uint16_t, MemoryLink*> s_listeners;

ConnectionId_t IdOf(const Pipe& acPipe) noexcept
{
    return reinterpret_cast<ConnectionId_t>(&acPipe);
}

struct MemoryLink final : Net::Link
{
    MemoryLink() = default;
    NO_COPY_MOVE(MemoryLink);

    ~MemoryLink() override
    {
        if (m_port)
            s_listeners.erase(m_port);
        // A game that went without a word: the far side times out.
        for (const auto& pPipe : m_pipes)
        {
            Way& far = Far(*pPipe);
            if (!far.Gone)
                far.InFlight.push_back({s_now + ToDuration(kTimeoutMs), far.NextOrder++, LinkEvent::Kind::kTimeout, {}, 0, true});
            Near(*pPipe).Gone = true;
        }
    }

    bool Listen(uint16_t aPort, bool, size_t) noexcept override
    {
        if (s_listeners.contains(aPort))
            return false;
        m_server = true;
        m_port = aPort;
        s_listeners[aPort] = this;
        return true;
    }

    uint16_t ListenLocal(size_t aPeers) noexcept override
    {
        for (uint16_t port = 49152; port != 0; ++port)
            if (Listen(port, false, aPeers))
                return port;
        return 0;
    }

    bool Open(size_t aPeers) noexcept override
    {
        m_slots = std::min(aPeers, m_slotIds.size());
        return true;
    }

    ConnectionId_t Connect(const ENetAddress& acAddress) noexcept override
    {
        // The line its game was given (Party::Join), kept for its reconnects.
        if (!m_line)
            m_line = {std::exchange(s_nextConditions, {}), s_nextSeed};
        // enet_host_connect takes the first peer that is free (one reset is), or none.
        size_t slot = 0;
        while (slot < m_slots && std::ranges::any_of(m_pipes, [&](const auto& acpPipe) { return acpPipe->Slot == slot; }))
            ++slot;
        if (slot == m_slots)
            return 0;
        const auto pPipe = std::make_shared<Pipe>();
        pPipe->Slot = slot;
        pPipe->Port = acAddress.port;
        pPipe->Conditions = m_line->first;
        pPipe->Random.seed(m_line->second);
        m_pipes.push_back(pPipe);
        const auto cListener = s_listeners.find(acAddress.port);
        if (cListener == s_listeners.end())
        {
            // Nobody listens: refused after the round trip, as loopback's port unreachable ends enet's try.
            pPipe->ToServer.Gone = true;
            pPipe->ToClient.InFlight.push_back({s_now + ToDuration(2.0 * pPipe->Conditions.DelayMs), 0, LinkEvent::Kind::kTimeout, {}, 0, true});
            return Id(*pPipe);
        }
        cListener->second->m_pipes.push_back(pPipe);
        // The handshake: the host hears it after one way, this game after the round trip.
        pPipe->Queue(pPipe->ToServer, LinkEvent::Kind::kConnect, nullptr, 0, 0, true);
        pPipe->Queue(pPipe->ToClient, LinkEvent::Kind::kConnect, nullptr, 0, 0, true);
        pPipe->ToClient.InFlight.back().Due += ToDuration(pPipe->Conditions.DelayMs);
        pPipe->ToClient.LastReliable = pPipe->ToClient.InFlight.back().Due;
        return Id(*pPipe);
    }

    bool Poll(LinkEvent& aEvent) noexcept override
    {
        if (TakeStray(aEvent))
            return true;
        // The pipes in the order they connected, the earliest message first.
        for (auto it = m_pipes.begin(); it != m_pipes.end(); ++it)
        {
            if (!TakeDue(Near(**it), m_message))
                continue;
            if (m_message.Kind == LinkEvent::Kind::kConnect && !m_server)
                (*it)->Verified = true;
            aEvent = {m_message.Kind, Id(**it), m_message.Data, m_message.Code};
            if (m_message.Kind == LinkEvent::Kind::kReceive)
            {
                m_totals.ReceivedBytes += static_cast<uint32_t>(m_message.Data.size());
                ++m_totals.ReceivedPackets;
            }
            if (m_message.Kind == LinkEvent::Kind::kDisconnect || m_message.Kind == LinkEvent::Kind::kTimeout)
            {
                // A later disconnect's sender hears its own end once this side has taken it, one way on.
                if (m_message.Later)
                    Far(**it).InFlight.push_back({s_now + ToDuration((*it)->Conditions.DelayMs), Far(**it).NextOrder++,
                                                  LinkEvent::Kind::kDisconnect, {}, m_message.Code, true});
                Far(**it).Gone = true;
                m_pipes.erase(it);
            }
            return true;
        }
        return false;
    }

    bool Send(ConnectionId_t aConnection, const void* apData, uint32_t aSize, bool aReliable) noexcept override
    {
        Pipe* pPipe = Find(aConnection);
        if (!pPipe)
            return false;
        m_totals.SentBytes += aSize;
        ++m_totals.SentPackets;
        Queue(*pPipe, LinkEvent::Kind::kReceive, apData, aSize, 0, aReliable);
        return true;
    }

    void Flush() noexcept override {}

    void Disconnect(ConnectionId_t aConnection, uint32_t aCode, bool aLater) noexcept override
    {
        // At once, what it sent and the far side has yet to take is lost (enet_peer_disconnect resets the queues).
        // Later, it stays this side's until its own disconnect event (once the far side takes it) or a timeout.
        Pipe* pPipe = Find(aConnection);
        if (!pPipe)
            return;
        Way& far = Far(*pPipe);
        // A game's handshake not done ends at once too (enet_peer_disconnect on a CONNECTING peer resets it).
        if (!aLater || far.Gone || (!m_server && !pPipe->Verified))
        {
            std::erase_if(far.InFlight, [](const Message& acMessage) { return acMessage.Kind == LinkEvent::Kind::kReceive; });
            Queue(*pPipe, LinkEvent::Kind::kDisconnect, nullptr, 0, aCode, true);
            Forget(aConnection);
            return;
        }
        Queue(*pPipe, LinkEvent::Kind::kDisconnect, nullptr, 0, aCode, true);
        if (!far.InFlight.empty() && far.InFlight.back().Kind == LinkEvent::Kind::kDisconnect)
            far.InFlight.back().Later = true;
    }

    void Reset(ConnectionId_t aConnection) noexcept override
    {
        Forget(aConnection);
    }

    [[nodiscard]] std::optional<Net::ConnectionQuality> Quality(ConnectionId_t aConnection) const noexcept override
    {
        const Pipe* cpPipe = Find(aConnection);
        if (!cpPipe)
            return std::nullopt;
        const auto& cConditions = cpPipe->Conditions;
        // Reliable messages not delivered yet: their bytes, and as enet's queue of reliable commands.
        uint32_t bytes = 0, count = 0;
        for (const Message& cMessage : Far(*cpPipe).InFlight)
            if (cMessage.Reliable && cMessage.Kind == LinkEvent::Kind::kReceive)
            {
                bytes += static_cast<uint32_t>(cMessage.Data.size());
                ++count;
            }
        return Net::ConnectionQuality{aConnection, static_cast<uint32_t>(2 * cConditions.DelayMs),
                                      static_cast<uint32_t>(cConditions.JitterMs), bytes, count,
                                      static_cast<double>(cConditions.LossPercent)};
    }

    [[nodiscard]] uint16_t PeerPort(ConnectionId_t) const noexcept override
    {
        return 0; // no tunnels here
    }

    [[nodiscard]] Net::WireTotals Totals() const noexcept override
    {
        return m_totals;
    }

  private:
    Way& Near(Pipe& aPipe) const noexcept
    {
        return m_server ? aPipe.ToServer : aPipe.ToClient;
    }
    Way& Far(Pipe& aPipe) const noexcept
    {
        return m_server ? aPipe.ToClient : aPipe.ToServer;
    }
    [[nodiscard]] const Way& Far(const Pipe& acPipe) const noexcept
    {
        return m_server ? acPipe.ToClient : acPipe.ToServer;
    }

    void Queue(Pipe& aPipe, LinkEvent::Kind aKind, const void* apData, uint32_t aSize, uint32_t aCode, bool aReliable)
    {
        aPipe.Queue(Far(aPipe), aKind, apData, aSize, aCode, aReliable);
    }

    [[nodiscard]] Pipe* Find(ConnectionId_t aConnection) const noexcept
    {
        const auto cIt = std::ranges::find_if(m_pipes, [&](const auto& acpPipe) { return Id(*acpPipe) == aConnection; });
        return cIt == m_pipes.end() ? nullptr : cIt->get();
    }

    void Forget(ConnectionId_t aConnection) noexcept
    {
        const auto cIt = std::ranges::find_if(m_pipes, [&](const auto& acpPipe) { return Id(*acpPipe) == aConnection; });
        if (cIt == m_pipes.end())
            return;
        Near(**cIt).Gone = true;
        // The far side's disconnect still on its way is enet's datagram for this peer's slot, whoever holds it next.
        if (!m_server)
            for (Message& message : Near(**cIt).InFlight)
                if (message.Kind == LinkEvent::Kind::kDisconnect)
                    m_strays.push_back({(*cIt)->Slot, (*cIt)->Port, std::move(message)});
        Near(**cIt).InFlight.clear();
        m_pipes.erase(cIt);
    }

    // A connection's id: the host's peer per pipe; a game's, its enet peer, the same pointer for every connection in it.
    [[nodiscard]] ConnectionId_t Id(const Pipe& acPipe) const noexcept
    {
        return m_server ? IdOf(acPipe) : reinterpret_cast<ConnectionId_t>(&m_slotIds[acPipe.Slot]);
    }

    // An old connection's disconnect reaching its slot: enet skips the session check while the peer there still
    // connects to the same host (outgoingPeerID 0xFFF, enet_protocol_handle_incoming_commands) and ends that
    // connection with the old reason. Else (no peer there, another host, or its own session) enet drops it.
    bool TakeStray(LinkEvent& aEvent) noexcept
    {
        for (auto it = m_strays.begin(); it != m_strays.end();)
        {
            if (it->Sent.Due > s_now)
            {
                ++it;
                continue;
            }
            const auto cHolder = std::ranges::find_if(m_pipes, [&](const auto& acpPipe) { return acpPipe->Slot == it->Slot; });
            if (cHolder != m_pipes.end() && !(*cHolder)->Verified)
            {
                // The holder's own connect, due first, verifies it before the stray arrives.
                const auto& cInFlight = Near(**cHolder).InFlight;
                const auto cConnect = std::ranges::find(cInFlight, LinkEvent::Kind::kConnect, &Message::Kind);
                if (cConnect != cInFlight.end() && cConnect->Due < it->Sent.Due && cConnect->Due <= s_now)
                {
                    ++it;
                    continue;
                }
            }
            const Stray cStray = std::move(*it);
            m_strays.erase(it);
            // Dropped: look again from the first.
            if (cHolder == m_pipes.end() || (*cHolder)->Verified || (*cHolder)->Port != cStray.Port)
            {
                it = m_strays.begin();
                continue;
            }
            const Message& cMessage = cStray.Sent;
            Pipe& pipe = **cHolder;
            // The host had answered its connect: that peer times out there.
            pipe.ToServer.InFlight.push_back({s_now + ToDuration(kTimeoutMs), pipe.ToServer.NextOrder++, LinkEvent::Kind::kTimeout, {}, 0, true});
            m_message = cMessage;
            aEvent = {LinkEvent::Kind::kDisconnect, Id(pipe), {}, cMessage.Code};
            Forget(Id(pipe));
            return true;
        }
        return false;
    }

    bool m_server{};
    uint16_t m_port{};
    std::optional<std::pair<NetConditions, uint32_t>> m_line;
    std::vector<std::shared_ptr<Pipe>> m_pipes;
    size_t m_slots{}; // a game's enet peers (Open)
    std::array<char, 4> m_slotIds{}; // their ids' addresses
    struct Stray
    {
        size_t Slot{};
        uint16_t Port{};
        Message Sent;
    };
    std::vector<Stray> m_strays; // a reset connection's far side's disconnect, for its slot
    Message m_message; // the last event's, its data valid until the next Poll
    Net::WireTotals m_totals;
};

std::unique_ptr<Net::Link> MakeMemoryLink()
{
    return std::make_unique<MemoryLink>();
}
} // namespace

namespace TestTime
{
void Install()
{
    s_on = true;
    GameClock::SetSource(&Now);
    Net::LinkMakerSlot().store(&MakeMemoryLink);
}

bool On() noexcept
{
    return s_on;
}

void Advance(double aMs) noexcept
{
    s_now += ToDuration(aMs);
}

void NewParty() noexcept
{
    s_now = std::chrono::ceil<std::chrono::seconds>(s_now) + std::chrono::seconds(1);
}
} // namespace TestTime

EnetLine::EnetLine() noexcept
{
    Net::LinkMakerSlot().store(nullptr);
}

EnetLine::~EnetLine()
{
    if (s_on)
        Net::LinkMakerSlot().store(&MakeMemoryLink);
}

namespace MemoryLine
{
void SetNextConditions(const NetConditions& acConditions, uint32_t aSeed) noexcept
{
    s_nextConditions = acConditions;
    s_nextSeed = aSeed;
}
} // namespace MemoryLine
} // namespace GameTest
