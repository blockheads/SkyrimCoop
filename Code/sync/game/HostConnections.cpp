#include <PartySize.h>
#include <algorithm>
#include <game/Connections.h>
#include <join/SteamRoom.h>
#include <join/rules/Arrival.h>
#include <join/rules/Compatibility.h>
#include <join/rules/Connections.h>
#include <join/rules/Picker.h>

namespace Coop
{
using Payloads::Answer;
using Payloads::Refusal;

namespace
{
Refusal RefuseMismatch(GameMismatch::Kind aKind)
{
    using enum GameMismatch::Kind;
    switch (aKind)
    {
    case WrongBuild:
        return Refusal::WrongBuild;
    case WrongGame:
        return Refusal::WrongGame;
    case ModsDiffer:
        return Refusal::ModsDiffer;
    }
    return Refusal::Protocol;
}
} // namespace

uint16_t NetworkGame::Host(WorldId aWorld, Character aLocal, const WorldSave* apSaved)
{
    if (!Closed())
        return 0;
    m_failure = DescribeFailure(JoinReason::HostFailed);
    if (aWorld == WorldId{})
        return 0;
    auto link = Net::MakeLink();
    const auto port = link->ListenLocal(kMaxPartyPlayers - 1);
    if (!port)
        return 0;
    aLocal.body = Admission::Body(Admission::kHost);
    auto game = std::make_unique<Game>(aWorld, Admission::kHost, Admission::kHost, aLocal.body, m_ports);
    if (!game->OpenHost(aLocal, apSaved))
        return 0;
    m_failure = {};
    m_resumeBag = std::move(aLocal.bag);
    m_game = std::move(game);
    m_line = std::make_unique<Line>(std::move(link), HostConnections{*this});
    RenewInput();
    return port;
}

bool NetworkGame::Hosting() const
{
    return m_line && std::holds_alternative<HostConnections>(m_line->side);
}

bool NetworkGame::Held() const
{
    return Hosting() && std::get<HostConnections>(m_line->side).held;
}

bool NetworkGame::HoldHost()
{
    if (!Hosting())
        return false;
    std::get<HostConnections>(m_line->side).held = true;
    m_input->replaced = true;
    return true;
}

bool NetworkGame::ResumeHost(WorldId aNext, const Character& aLocal, const WorldSave* apLoaded)
{
    if (!HoldHost())
        return false;
    if (!m_game->ResumeHost(aNext, aLocal, apLoaded))
    {
        Close(DescribeFailure(JoinReason::HostResumeFailed));
        return false;
    }
    m_resumeBag = aLocal.bag;
    RenewInput();
    std::get<HostConnections>(m_line->side).held = false;
    return true;
}

bool NetworkGame::HasGuests() const
{
    if (!Hosting())
        return false;
    const auto& host = std::get<HostConnections>(m_line->side);
    return std::ranges::any_of(host.connections, [](const auto& aRow) {
        return std::holds_alternative<HostConnections::Admitted>(aRow.second);
    });
}

uint64_t NetworkGame::HostConnections::Account(Peer aPeer) const
{
    return net.m_account ? net.m_account(net.m_line->link->PeerPort(aPeer)) : 0;
}

bool NetworkGame::HostConnections::Start(Peer aPeer, uint64_t aNow)
{
    if (net.m_room)
    {
        const auto port = net.m_line->link->PeerPort(aPeer);
        if (!net.m_room->Account(port) || !tunnels.try_emplace(port, aPeer).second)
            return false;
    }
    return connections.try_emplace(aPeer, Pending{aNow}).second;
}

bool NetworkGame::HostConnections::Receive(Peer aPeer, std::span<const uint8_t> aData, uint64_t aNow)
{
    const auto it = connections.find(aPeer);
    if (it == connections.end())
        return false;
    if (const auto* route = std::get_if<Admitted>(&it->second))
    {
        if (!held)
            net.Deliver(aPeer, aNow, route->incoming, aData);
        return true;
    }
    auto& join = std::get<Pending>(it->second);
    if (!join.account)
    {
        join.account = Account(aPeer);
        if (!join.account)
            return false;
        Payloads::Hello hello;
        if (!Admission::Read(aData, hello))
            return Refuse(aPeer, Refusal::Protocol);
        if (const auto mismatch = CompareGames(net.m_install.View(), hello.install.View()))
            return Refuse(aPeer, RefuseMismatch(mismatch->kind), DescribeMismatch(*mismatch));
        return true;
    }

    Payloads::Choice choice;
    if (join.offered.world == WorldId{} || join.selected || !Admission::Read(aData, choice))
        return false;
    // A new catalogue can cross the player's click on the previous world.
    if (choice.selection.offered != join.offered.world)
        return true;
    join.since = aNow;
    join.selected = std::move(choice.selection);
    return true;
}

bool NetworkGame::HostConnections::Offer(Peer aPeer, Pending& aJoin)
{
    const auto& game = *net.m_game;
    Catalogue catalogue{game.World(), game.Story()};
    for (const auto& saved : game.SavedCharacters(aJoin.account))
    {
        // A character in transit still has an offline row until installation succeeds.
        const auto preview = game.Preview(saved);
        if (!preview)
            continue;
        auto entry = ListCharacter(catalogue.records.size(), DescribeCharacter(*preview));
        if (entry.label)
            catalogue.records.push_back(std::move(*entry.label));
        if (entry.full)
            break;
    }
    aJoin.selected.reset();
    aJoin.queued = false;
    aJoin.offered = std::move(catalogue);
    return net.Send(aPeer, Wire::ToBytes(Answer{.catalogue = aJoin.offered}), true);
}

bool NetworkGame::HostConnections::Admit(Peer aPeer, Pending& aJoin)
{
    auto& game = *net.m_game;
    const PlayerId player{nextPlayer};
    if (!aJoin.selected)
        return false;
    const auto& choice = *aJoin.selected;
    const auto record = Identify(choice, aJoin.account, Admission::Body(player), game.SavedCharacters(aJoin.account));
    const auto preview = record ? game.Preview(*record) : std::nullopt;
    switch (DecidePick(aJoin.offered, choice, record, preview))
    {
    case PickStep::Refresh:
        return Offer(aPeer, aJoin);
    case PickStep::Unavailable:
        return Refuse(aPeer, Refusal::Unavailable);
    case PickStep::Occupied:
        return Refuse(aPeer, Refusal::Occupied);
    case PickStep::Enter:
        break;
    }
    const bool ready = game.CanReceivePlayer(choice.shown.id);
    auto result = AdmitChoice(ready, record.has_value());
    if (result == AdmissionResult::Queue)
    {
        aJoin.queued = true;
        return true;
    }
    if (result == AdmissionResult::Attempt && record)
        result = AdmitChoice(ready, record.has_value(), game.Enter(player, *record));
    if (result != AdmissionResult::Entered)
        return Refuse(aPeer, Refusal::Busy);
    ++nextPlayer;
    connections.at(aPeer) = Admitted{player, game.Bind(player)};
    return net.Send(aPeer, Wire::ToBytes(Answer{.catalogue = {game.World(), game.Story()}, .seat = player}), true);
}

bool NetworkGame::HostConnections::Refuse(Peer aPeer, Refusal aReason, std::string aMismatch)
{
    const Answer answer{.reason = aReason, .mismatch = std::move(aMismatch)};
    net.m_game->Tools().Refuse(HostRefusalNotice(Admission::DescribeRefusal(answer)));
    const bool sent = net.Send(aPeer, Wire::ToBytes(answer), true);
    net.m_line->link->Disconnect(aPeer, 1, sent);
    connections.erase(aPeer);
    return true;
}

void NetworkGame::HostConnections::Advance(uint64_t aNow)
{
    for (auto it = connections.begin(); it != connections.end();)
    {
        const auto peer = it->first;
        auto* join = std::get_if<Pending>(&it->second);
        ++it; // A refusal removes this connection.
        if (!join)
            continue;
        const PendingJoin pending{join->account, join->offered.world, join->selected.has_value(), join->queued,
                                  join->since};
        const auto step = AdvanceJoin(pending, net.m_game->World(),
                                      join->selected && net.m_game->CanReceivePlayer(join->selected->shown.id), aNow);
        if (step == HostHandshake::Timeout)
        {
            Refuse(peer, Refusal::TimedOut);
            continue;
        }
        if (step == HostHandshake::Wait)
            continue;
        if (Account(peer) == join->account && (step == HostHandshake::Offer ? Offer(peer, *join) : Admit(peer, *join)))
            continue;
        net.m_line->link->Disconnect(peer, 1);
        Drop(peer);
    }
}

void NetworkGame::HostConnections::CloseRejected()
{
    for (auto it = connections.begin(); it != connections.end();)
    {
        const auto& [peer, connection] = *it++;
        const auto* seat = std::get_if<Admitted>(&connection);
        if (!seat || net.m_game->HasSeat(seat->player))
            continue;
        // NotifyEntry is already queued. A silent guest may never close its end.
        net.m_line->link->Disconnect(peer, 1, true);
        Drop(peer);
    }
}

NetworkGame::Peer NetworkGame::HostConnections::Destination(PlayerId aPlayer) const
{
    for (const auto& [peer, state] : connections)
        if (const auto* route = std::get_if<Admitted>(&state); route && route->player == aPlayer)
            return peer;
    return 0;
}

void NetworkGame::HostConnections::EndTunnel(Peer aPeer)
{
    // Steam loss arrives by port. ENet has already reset the peer, so look up its original binding.
    const auto route = std::ranges::find_if(tunnels, [aPeer](const auto& aRow) { return aRow.second == aPeer; });
    if (route == tunnels.end())
        return;
    net.m_room->Disconnect(route->first);
    tunnels.erase(route);
}

void NetworkGame::HostConnections::Drop(Peer aPeer)
{
    const auto row = connections.extract(aPeer);
    if (row.empty())
        return;
    if (const auto* route = std::get_if<Admitted>(&row.mapped()))
        net.m_game->Leave(route->player);
}

void NetworkGame::HostConnections::Close()
{
    for (const auto& [peer, state] : connections)
        net.m_line->link->Disconnect(peer, 0);
}
} // namespace Coop
