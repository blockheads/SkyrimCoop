#include <copy/rules/Population.h>
#include <game/Connections.h>
#include <join/SteamRoom.h>
#include <limits>
#include <utility>

namespace Coop
{
ActorLife Admission::Body(PlayerId aPlayer)
{
    return {PlayerSubject(aPlayer), LifeId{1}};
}

JoinFailure Admission::DescribeRefusal(const Payloads::Answer& aAnswer)
{
    using Payloads::Refusal;
    switch (aAnswer.reason)
    {
    case Refusal::Protocol:
    case Refusal::WrongBuild:
        return DescribeFailure(JoinReason::WrongBuild, aAnswer.mismatch);
    case Refusal::WrongGame:
        return DescribeFailure(JoinReason::WrongGame, aAnswer.mismatch);
    case Refusal::ModsDiffer:
        return DescribeFailure(JoinReason::ModsDiffer, aAnswer.mismatch);
    case Refusal::Unavailable:
        return CharacterUnavailable();
    case Refusal::Occupied:
        return CharacterOccupied();
    case Refusal::Busy:
        return HostBusy();
    case Refusal::TimedOut:
        return DescribeFailure(JoinReason::TimedOut);
    case Refusal::None:
        return {};
    }
    return DescribeFailure(JoinReason::Refused);
}

NetworkGame::NetworkGame(GamePorts aPorts, LocalInstall aInstall, SteamRoom& aRoom)
    : NetworkGame(std::move(aPorts), std::move(aInstall), 0, [&aRoom](uint16_t aPort) { return aRoom.Account(aPort); })
{
    m_room = &aRoom;
}

NetworkGame::NetworkGame(GamePorts aPorts, LocalInstall aInstall, uint64_t aLocalAccount, AccountLookup aAccount)
    : m_ports(std::move(aPorts)), m_install(std::move(aInstall)), m_localAccount(aLocalAccount),
      m_account(std::move(aAccount))
{
}

NetworkGame::~NetworkGame()
{
    Close();
}

void NetworkGame::Fail(JoinFailure aFailure)
{
    // Disconnect and Steam teardown can follow a more specific refusal in the same poll.
    if (Reason() == JoinReason::None)
        m_failure = std::move(aFailure);
}

bool NetworkGame::InParty() const
{
    return !Finishing() && Playing() && (Hosting() || m_game->Entry().phase == EntryPhase::Ready);
}

Net::WireTotals NetworkGame::Totals() const
{
    return m_line ? m_line->link->Totals() : Net::WireTotals{};
}

std::vector<PlayerConnection> NetworkGame::Connections() const
{
    std::vector<PlayerConnection> rows;
    if (!Playing() || Finishing())
        return rows;

    // Match the current roster to the same routes used for sends. Guests only route to the host.
    const auto& link = *m_line->link;
    for (const auto& [player, profile] : m_game->Tools().Members())
    {
        const auto peer = std::visit([player](const auto& aSide) { return aSide.Destination(player); }, m_line->side);
        if (!peer)
            continue;
        if (const auto quality = link.Quality(peer))
        {
            const auto ping = m_room ? m_room->StatusFor(link.PeerPort(peer)).pingMs : std::nullopt;
            rows.push_back({player, profile.name, *quality, ping});
        }
    }
    return rows;
}

bool NetworkGame::Send(Peer aPeer, const std::string& aBytes, bool aReliable)
{
    return aBytes.size() <= std::numeric_limits<uint32_t>::max() &&
           m_line->link->Send(aPeer, aBytes.data(), static_cast<uint32_t>(aBytes.size()), aReliable);
}

void NetworkGame::RenewInput()
{
    if (m_input)
        m_input->replaced = true;
    m_input = std::make_shared<GameInput>();
    if (m_game && !Hosting())
        m_input->loot = LootWorld::Guest;
    GateTravel();
}

void NetworkGame::GateTravel()
{
    // An input opens before its next Deliver, and 40438 finds the gate through it. The bag still waits.
    if (m_game && m_input && InParty() && !m_input->replaced)
        if (const auto gate = m_game->Trips().Gate(); m_input->travel.load() != gate)
            m_input->travel.store(gate);
}

bool NetworkGame::Replacing()
{
    if (!m_input || !m_input->replaced)
        return false;
    if (m_game && (m_game->Loading() == LoadResult::Pending || m_game->Loading() == LoadResult::Reverting))
        return true;
    Close();
    return true;
}

void NetworkGame::Deliver(Peer aPeer, uint64_t aNow, const Connection& aInbox, std::span<const uint8_t> aBytes)
{
    std::string bytes(aBytes.begin(), aBytes.end());
    if (m_observer)
        m_observer({aNow, aPeer, true, Hosting(), bytes});
    aInbox.Receive(std::move(bytes));
}

void NetworkGame::Pump(auto& aSide, uint64_t aNow, bool aReplacing)
{
    auto& link = *m_line->link;
    Net::LinkEvent event;
    using Kind = Net::LinkEvent::Kind;
    while (Reason() == JoinReason::None && link.Poll(event))
    {
        const auto peer = event.Connection;
        if (event.Type == Kind::kDisconnect || event.Type == Kind::kTimeout)
        {
            if (auto* host = std::get_if<HostConnections>(&m_line->side); host && m_room)
                host->EndTunnel(peer);
            aSide.Drop(peer, event.Code);
            continue;
        }
        const bool accepted =
            event.Type == Kind::kConnect ? aSide.Start(peer, aNow) : aSide.Receive(peer, event.Data, aNow);
        if (!accepted)
        {
            link.Disconnect(peer, 1);
            aSide.Drop(peer);
        }
    }
    if (Reason() != JoinReason::None)
        return;
    if (Held())
        return link.Flush();
    if (m_game)
    {
        const auto world = m_game->World();
        if (aReplacing || !InParty() || m_resumeBag || !m_game->AcceptingInput())
            m_input->playing = false;
        if (!aReplacing && InParty())
            m_input->Deliver(*m_game, !m_resumeBag);
        m_game->UpdateAt(aNow);
        if (!m_game->AcceptingInput())
            m_input->playing = false;
        if (m_game->World() != world || (aReplacing && m_game->Loading() == LoadResult::Loaded))
            RenewInput();
    }

    // Admit against this frame's world and clock. Queue the seat before any of its game packets.
    aSide.Advance(aNow);
    const auto canSendBackground = [this, &aSide](PlayerId aPlayer) {
        const auto peer = aSide.Destination(aPlayer);
        const auto& transport = *m_line->link;
        return peer && transport.CanSendBackground(peer) &&
               (!m_room || m_room->StatusFor(transport.PeerPort(peer)).queueEmpty);
    };
    if (m_game)
        for (const auto& packet : m_game->Outgoing(canSendBackground))
        {
            const auto peer = aSide.Destination(packet.destination);
            if (!peer)
                continue;
            if (Send(peer, packet.bytes, packet.reliable))
            {
                if (m_observer)
                    m_observer({aNow, peer, false, !Hosting(), packet.bytes});
            }
            else if (packet.reliable)
            {
                link.Disconnect(peer, 1);
                aSide.Drop(peer);
            }
        }
    if (auto* host = std::get_if<HostConnections>(&m_line->side))
        host->CloseRejected();
    link.Flush();
}

void NetworkGame::Update(uint64_t aNow)
{
    const bool replacing = !Held() && Replacing();
    if (!m_line)
        return;
    if (m_finishing)
    {
        // Poll services ACKs and resends. Never wait on a vanished host to restore the solo game.
        constexpr uint64_t kDrainMs = 2000;
        Net::LinkEvent event;
        while (m_line->link->Poll(event))
            if (event.Type == Net::LinkEvent::Kind::kDisconnect || event.Type == Net::LinkEvent::Kind::kTimeout)
            {
                std::get<GuestConnection>(m_line->side).host = 0;
                return Close();
            }
        if (aNow >= *m_finishing && aNow - *m_finishing >= kDrainMs)
            Close();
        return;
    }
    std::visit([&](auto& aSide) { Pump(aSide, aNow, replacing); }, m_line->side);
    if (Reason() != JoinReason::None)
        Close();
}

void NetworkGame::BetweenFrames()
{
    if (Held() || Finishing())
        return;
    static_cast<void>(Replacing());
    if (!m_game)
        return;
    if (!m_line)
    {
        if (!m_game->ReleaseWorld())
            return;
        // A refused guest load closes the link before the next frame can clear the fade.
        if (m_ports.saves && m_game->Loading() == LoadResult::Refused && m_game->Entry().phase == EntryPhase::Refused)
            m_ports.saves->ClearFade();
        m_game.reset();
        return;
    }
    GateTravel();
    if (m_resumeBag)
    {
        const auto current = m_ports.inventory.ReadStacks();
        if (!current)
            return;
        m_game->Items().ResumeLocal(*m_resumeBag, *current);
        m_resumeBag.reset();
    }
    // Only an incoming party image arms the change. A regular solo load during choice is unrelated.
    if (m_input && !Hosting() && m_game->Loading() == LoadResult::Requested && m_input->loot == LootWorld::Home)
        m_input->loot = LootWorld::Joining;
    m_game->BetweenFrames();
    if (m_input)
        m_input->PublishLife(*m_game);
}

void NetworkGame::Lost(uint16_t aPort, std::string_view aReason)
{
    if (!m_line)
        return;
    auto* host = std::get_if<HostConnections>(&m_line->side);
    if (!host)
    {
        // Steam can report the close before ENet receives the final unreliable ACK.
        if (Finishing())
            return Close();
        return Close(aReason);
    }
    const auto route = host->tunnels.extract(aPort);
    if (!route.empty())
    {
        m_line->link->Reset(route.mapped());
        host->Drop(route.mapped());
    }
}

void NetworkGame::Close(std::string_view aProblem)
{
    if (aProblem.empty())
        return Close();
    const auto guestReason = m_game ? JoinReason::LostConnection : JoinReason::Unreachable;
    Close(DescribeFailure(Hosting() ? JoinReason::HostFailed : guestReason, aProblem));
}

void NetworkGame::Close(JoinFailure aFailure)
{
    if (!m_line)
        return;
    Fail(std::move(aFailure));
    const bool replaced = m_input->replaced.exchange(true);
    if (m_game && (replaced || m_game->Loading() == LoadResult::Reverting))
        m_game->AbandonWorld();
    std::visit([](auto& aSide) { aSide.Close(); }, m_line->side);
    m_line->link->Flush();
    m_line.reset();
    m_input.reset();
    m_resumeBag.reset();
    m_finishing.reset();
}
} // namespace Coop
