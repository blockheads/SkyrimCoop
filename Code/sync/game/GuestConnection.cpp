#include <game/Connections.h>
#include <join/rules/Arrival.h>
#include <network/LoopbackPort.h>

namespace Coop
{
uint16_t NetworkGame::OpenGuest()
{
    if (!Closed())
        return 0;
    m_refusal = {};
    auto link = Net::MakeLink();
    const auto port = link->ListenLocal(1);
    if (!port)
    {
        m_problem = "Could not bind the local ENet port.";
        return 0;
    }
    m_problem.clear();
    m_line = std::make_unique<Line>(std::move(link), GuestConnection{*this});
    RenewInput();
    return port;
}

bool NetworkGame::Connect(uint16_t aPort)
{
    if (!aPort || m_game || (!m_line && !OpenGuest()))
        return false;
    auto& guest = std::get<GuestConnection>(m_line->side);
    if (guest.host)
        return false;
    guest.host = m_line->link->Connect(Net::LoopbackAddress(aPort));
    if (guest.host)
        return true;
    Close("Could not connect to the host through Steam. Ask for another invite.");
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
    if (!offer || aChoice.offered != offer->world)
        return false;
    auto& guest = std::get<GuestConnection>(m_line->side);
    if (!Send(guest.host, Wire::ToBytes(Payloads::Choice{.selection = aChoice}), true))
        return false;
    guest.selected = aChoice.offered;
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
        incoming->Receive({aData.begin(), aData.end()});
        return true;
    }

    Payloads::Answer answer;
    if (!Admission::Read(aData, answer))
        return false;
    if (answer.reason != Payloads::Refusal::None)
    {
        net.m_refusal = answer.reason;
        net.m_problem = Admission::DescribeRefusal(answer);
        return false;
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
    if (answer.seat <= Admission::kHost || world != selected || !answer.catalogue.records.empty())
        return false;
    net.m_game =
        std::make_unique<Game>(world, answer.seat, Admission::kHost, Admission::Body(answer.seat), net.m_ports);
    net.m_game->WaitForEntry();
    incoming = net.m_game->Bind(Admission::kHost);
    since = aNow;
    return true;
}

void NetworkGame::GuestConnection::Advance(uint64_t aNow)
{
    if (!host || offer || net.InParty())
    {
        since.reset();
        return;
    }
    if (!since)
        since = aNow;
    if (net.m_game)
    {
        if (!net.m_game->LoadProblem().empty())
        {
            net.m_problem = net.m_game->LoadProblem();
            return;
        }
        switch (net.m_game->Entry().phase)
        {
        case EntryPhase::Refused:
            net.m_problem = "Skyrim refused to save or load the party's world.";
            return;
        case EntryPhase::Failed:
            net.m_problem = "Skyrim could not load the party's world.";
            return;
        case EntryPhase::TimedOut:
            net.m_problem = "The host could not finish saving the world in time.";
            return;
        default:
            break;
        }
    }
    // The initial greeting has a short deadline. Choice processing and installation each have a save budget.
    const bool expired =
        selected == WorldId{} ? aNow >= *since && aNow - *since >= Admission::kHandshakeMs : Expired(*since, aNow);
    if (expired)
    {
        net.m_refusal = Payloads::Refusal::TimedOut;
        net.m_problem = Admission::DescribeRefusal({.reason = Payloads::Refusal::TimedOut});
    }
}

NetworkGame::Peer NetworkGame::GuestConnection::Destination(PlayerId aPlayer) const
{
    return aPlayer == Admission::kHost ? host : 0;
}

void NetworkGame::GuestConnection::Drop(Peer aPeer)
{
    if (aPeer == host)
    {
        host = 0;
        if (net.m_problem.empty())
            net.m_problem = "The connection to the host ended.";
    }
}

void NetworkGame::GuestConnection::Close()
{
    if (host)
        net.m_line->link->Disconnect(host, 0);
}
} // namespace Coop
