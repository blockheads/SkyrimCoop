#include <Opcodes.h>
#include <PartySize.h>
#include <Wire/Archive.h>
#include <algorithm>
#include <copy/rules/Population.h>
#include <harness/TestHarness/Play/LocalSession.h>
#include <limits>
#include <network/LoopbackPort.h>

namespace Coop
{
namespace
{
constexpr PlayerId kHost{1};
constexpr uint32_t kProtocol = 11;
constexpr uint64_t kHandshakeMs = 15000;

struct Introduction
{
    uint32_t version{};
    std::string order;
    Bag bag;
    template <class T> void Fields(T& a) noexcept
    {
        a(version, order, Wire::List(bag, 65536));
    }
};

struct Assignment
{
    uint32_t version{};
    WorldId world{};
    PlayerId player{};
    template <class T> void Fields(T& a) noexcept
    {
        a(version, world, player);
    }
};

bool Read(std::span<const uint8_t> aData, auto& aMessage)
{
    Wire::Buffer::Reader reader(aData);
    Wire::Read(reader, aMessage);
    return !reader.Failed() && reader.BitsLeft() < 8 && aMessage.version == kProtocol;
}

// A player is distinct from every placed Skyrim form, including 0x14 in each game.
ActorLife Body(PlayerId aPlayer)
{
    return {PlayerSubject(aPlayer), LifeId{1}};
}
} // namespace

LocalSession::LocalSession(GamePorts aPorts, std::string aLoadOrder, Bag aBag)
    : m_ports(aPorts), m_loadOrder(std::move(aLoadOrder)), m_bag(std::move(aBag))
{
}

LocalSession::~LocalSession()
{
    Close();
}

uint16_t LocalSession::Host(WorldId aWorld)
{
    if (!Closed() || aWorld == WorldId{} || m_loadOrder.empty())
        return 0;
    auto link = Net::MakeLink();
    const auto port = link->ListenLocal(kMaxPartyPlayers - 1);
    if (port == 0)
        return 0;
    auto game = std::make_unique<Game>(aWorld, kHost, kHost, Body(kHost), m_ports);
    if (!game->Join(kHost, {Body(kHost)}, m_bag, {}, BagSource::AlreadyLoaded))
        return 0;
    m_link = std::move(link);
    m_game = std::move(game);
    m_input = std::make_shared<GameInput>();
    m_resuming = true;
    return port;
}

bool LocalSession::Connect(uint16_t aPort)
{
    if (!Closed() || !aPort || m_loadOrder.empty())
        return false;
    auto link = Net::MakeLink();
    if (!link->OpenLocal(1))
        return false;
    m_server = link->Connect(Net::LoopbackAddress(aPort));
    if (!m_server)
        return false;
    m_input = std::make_shared<GameInput>();
    m_link = std::move(link);
    return true;
}

bool LocalSession::Send(Peer aPeer, const std::string& aBytes, bool aReliable)
{
    return aBytes.size() <= std::numeric_limits<uint32_t>::max() &&
           m_link->Send(aPeer, aBytes.data(), static_cast<uint32_t>(aBytes.size()), aReliable);
}

bool LocalSession::Admit(Peer aPeer, std::span<const uint8_t> aData)
{
    Introduction hello;
    if (!Read(aData, hello) || hello.order != m_loadOrder || m_nextPlayer == 0)
        return false;
    const PlayerId player{m_nextPlayer++};
    if (!m_game->Join(player, {Body(player)}, std::move(hello.bag), {}, BagSource::AlreadyLoaded))
        return false;
    m_routes.emplace(aPeer, Route{player, m_game->Bind(player)});
    // Enqueue the assignment on the same reliable channel before flushing snapshots.
    return Send(aPeer, Wire::ToBytes(Assignment{kProtocol, m_game->World(), player}), true);
}

bool LocalSession::Welcome(Peer aPeer, std::span<const uint8_t> aData)
{
    Assignment seat;
    if (aPeer != m_server || !Read(aData, seat) || seat.world == WorldId{} || seat.player <= kHost)
        return false;
    m_game = std::make_unique<Game>(seat.world, seat.player, kHost, Body(seat.player), m_ports);
    m_routes.emplace(aPeer, Route{kHost, m_game->Bind(kHost)});
    m_resuming = true;
    return true;
}

void LocalSession::Drop(Peer aPeer)
{
    m_waiting.erase(aPeer);
    if (aPeer == m_server)
        return Close();
    if (const auto route = m_routes.extract(aPeer))
        m_game->Leave(route.mapped().player);
}

void LocalSession::Poll(uint64_t aNow)
{
    Net::LinkEvent event;
    using Kind = Net::LinkEvent::Kind;
    while (m_link && m_link->Poll(event))
    {
        const auto peer = event.Connection;
        if (event.Type == Kind::kDisconnect || event.Type == Kind::kTimeout)
        {
            Drop(peer);
            continue;
        }
        if (event.Type == Kind::kConnect)
        {
            m_waiting[peer] = aNow + kHandshakeMs;
            if (!m_server || Send(peer, Wire::ToBytes(Introduction{kProtocol, m_loadOrder, m_bag}), true))
                continue;
        }
        else if (const auto route = m_routes.find(peer); route != m_routes.end())
        {
            route->second.incoming.Receive({event.Data.begin(), event.Data.end()});
            continue;
        }
        else if (m_waiting.erase(peer) && (m_server ? Welcome(peer, event.Data) : Admit(peer, event.Data)))
            continue;
        m_link->Disconnect(peer, 1);
        Drop(peer);
    }
    while (!m_waiting.empty())
    {
        const auto expired = std::ranges::find_if(m_waiting, [aNow](const auto& aRow) { return aRow.second <= aNow; });
        if (expired == m_waiting.end())
            break;
        m_link->Disconnect(expired->first, 1);
        Drop(expired->first);
    }
}

std::map<std::string, uint64_t> LocalSession::SentBytes() const
{
    std::map<std::string, uint64_t> bytes;
    for (unsigned i = 0; i < m_sent.size(); ++i)
        if (m_sent[i])
            bytes[m_server ? RequestName(i) : NotifyName(i)] = m_sent[i];
    return bytes;
}

void LocalSession::Flush()
{
    if (!m_link)
        return;
    if (m_game)
        for (const auto& packet : m_game->Outgoing())
        {
            const auto peer = std::ranges::find_if(
                m_routes, [&](const auto& aRow) { return aRow.second.player == packet.destination; });
            if (peer == m_routes.end())
                continue;
            if (Send(peer->first, packet.bytes, packet.reliable))
            {
                Wire::Buffer::Reader reader(packet.bytes);
                WorldId world{};
                Wire::Read(reader, world);
                uint64_t opcode{};
                if (reader.ReadBits(opcode, 8))
                    m_sent[opcode] += packet.bytes.size();
            }
            else if (packet.reliable)
            {
                m_link->Disconnect(peer->first, 1);
                Drop(peer->first);
                if (!m_link)
                    return;
            }
        }
    m_link->Flush();
}

void LocalSession::Update(uint64_t aNow)
{
    if (!m_link)
        return;
    if (m_input && m_input->replaced)
        return Close();
    Poll(aNow);
    if (!m_link)
        return;
    if (m_game)
    {
        const auto world = m_game->World();
        m_input->Deliver(*m_game, !m_resuming);
        m_game->UpdateAt(aNow);
        if (m_game->World() != world)
        {
            m_input->replaced = true;
            m_input = std::make_shared<GameInput>();
        }
    }
    Flush();
}

void LocalSession::BetweenFrames()
{
    if (m_input && m_input->replaced)
        Close();
    if (!m_game)
        return;
    if (!m_link)
    {
        // Peer loss can be detected inside the VM update. Only the main loop may release Havok bodies.
        auto* grips = m_ports.inventory.Grips();
        if (grips && !grips->FreeAll(m_worldReplaced))
            return;
        if (m_ports.copies && !m_ports.copies->Clear(m_worldReplaced))
            return;
        m_game.reset();
        return;
    }
    if (m_resuming)
    {
        const auto current = m_ports.inventory.ReadStacks();
        if (!current)
            return;
        m_game->Items().ResumeLocal(m_bag, *current);
        m_resuming = false;
    }
    m_game->BetweenFrames();
}

void LocalSession::Close()
{
    if (!m_link)
        return;
    m_worldReplaced = m_input->replaced.load();
    m_input->replaced = true;
    for (const auto& [peer, route] : m_routes)
        m_link->Disconnect(peer, 0);
    for (const auto& [peer, deadline] : m_waiting)
        m_link->Disconnect(peer, 0);
    m_link->Flush();
    m_waiting.clear();
    m_routes.clear();
    m_input.reset();
    m_server = 0;
    m_link.reset();
}
} // namespace Coop
