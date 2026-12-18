#include <game/Connections.h>
#include <join/SteamRoom.h>
#include <join/rules/Arrival.h>
#include <join/rules/JoinFailure.h>
#include <network/LoopbackPort.h>

namespace Coop
{
uint16_t NetworkGame::OpenGuest()
{
    if (!Closed())
        return 0;
    m_failure = {};
    auto link = Net::MakeLink();
    const auto port = link->ListenLocal(1);
    if (!port)
    {
        Fail(DescribeFailure(JoinReason::Unreachable));
        return 0;
    }
    m_line = std::make_unique<Line>(std::move(link), GuestConnection{*this});
    RenewInput();
    return port;
}

bool NetworkGame::Connect(uint16_t aPort)
{
    if (m_game || (!m_line && !OpenGuest()))
        return false;
    auto& guest = std::get<GuestConnection>(m_line->side);
    if (guest.host)
        return false;
    if (aPort)
        guest.host = m_line->link->Connect(Net::LoopbackAddress(aPort));
    if (guest.host)
        return true;
    Fail(DescribeFailure(JoinReason::Unreachable));
    Close();
    return false;
}

const std::optional<Catalogue>& NetworkGame::Offer() const
{
    static const std::optional<Catalogue> none;
    return Connecting() ? std::get<GuestConnection>(m_line->side).offer : none;
}

bool NetworkGame::Choose(const Selection& aChoice)
{
    const auto& offer = Offer();
    const auto account = m_room ? m_room->LocalAccount() : m_localAccount;
    if (!account || !offer || aChoice.offered != offer->world)
        return false;
    auto& guest = std::get<GuestConnection>(m_line->side);
    if (!Send(guest.host, Wire::ToBytes(Payloads::Choice{.selection = aChoice}), true))
    {
        Fail(DescribeFailure(JoinReason::Unreachable));
        Close();
        return false;
    }
    guest.selected = GuestChoice{offer->world, offer->story, aChoice.shown, account};
    guest.offer.reset();
    return true;
}

bool NetworkGame::GuestConnection::Start(Peer aPeer, uint64_t aNow)
{
    if (aPeer != host)
        return false;
    since = aNow;
    return net.Send(host, Wire::ToBytes(Payloads::Hello{.install = net.m_install}), true);
}

bool NetworkGame::GuestConnection::Receive(Peer aPeer, std::span<const uint8_t> aData, uint64_t aNow)
{
    if (aPeer != host)
        return false;
    if (incoming)
    {
        net.Deliver(aPeer, aNow, *incoming, aData);
        return true;
    }

    Payloads::Answer answer;
    if (!Admission::Read(aData, answer))
        return false;
    if (answer.reason != Payloads::Refusal::None)
    {
        net.Fail(Admission::DescribeRefusal(answer));
        return true;
    }
    const auto world = answer.catalogue.world;
    if (world == WorldId{} || answer.catalogue.story == StoryId{})
        return false;
    if (answer.seat == PlayerId{})
    {
        offer = std::move(answer.catalogue);
        selected = {};
        since.reset();
        return true;
    }
    if (answer.seat <= Admission::kHost || !selected || world != selected->world ||
        answer.catalogue.story != selected->story || !answer.catalogue.records.empty())
        return false;
    net.m_game =
        std::make_unique<Game>(world, answer.seat, Admission::kHost, Admission::Body(answer.seat), net.m_ports);
    net.m_game->WaitForEntry(selected);
    incoming = net.m_game->Bind(Admission::kHost);
    since = aNow;
    return true;
}

void NetworkGame::GuestConnection::Advance(uint64_t aNow)
{
    // Skyrim owns the prepared load. Installation has its own deadline from the actual load result.
    if (!host || offer || net.InParty() || (net.m_game && net.m_game->Life().Waiting()) ||
        (net.m_game && InstallingEntry(net.m_game->Entry().phase, net.m_game->Loading())))
    {
        since.reset();
        return;
    }
    if (net.m_game && receiving != net.m_game->World())
    {
        // Only an accepted transition starts another transfer budget, never a repeated status.
        receiving = net.m_game->World();
        since = aNow;
    }
    if (!since)
        since = aNow;
    if (net.m_game)
    {
        auto failure = EntryFailure(net.m_game->Entry().phase, net.m_game->LoadProblem());
        if (failure.reason != JoinReason::None)
            return net.Fail(std::move(failure));
    }
    // The initial greeting has a short deadline. Choice processing and installation each have a save budget.
    const bool expired = selected ? Expired(*since, aNow) : aNow >= *since && aNow - *since >= Admission::kHandshakeMs;
    if (expired)
        net.Fail(DescribeFailure(JoinReason::TimedOut));
}

NetworkGame::Peer NetworkGame::GuestConnection::Destination(PlayerId aPlayer) const
{
    return aPlayer == Admission::kHost ? host : 0;
}

void NetworkGame::GuestConnection::Drop(Peer aPeer, uint32_t aCode)
{
    if (aPeer == host)
    {
        host = 0;
        net.Fail(DescribeFailure(LostHost(net.m_game != nullptr, aCode)));
    }
}

void NetworkGame::FinishGuest(uint64_t aNow)
{
    if (Hosting() || !InParty())
        return;
    m_finishing = aNow;
    m_line->link->Disconnect(std::get<GuestConnection>(m_line->side).host, 0, true);
    m_line->link->Flush();
}

void NetworkGame::GuestConnection::Close()
{
    if (host)
        net.m_line->link->Disconnect(host, 0);
}
} // namespace Coop
