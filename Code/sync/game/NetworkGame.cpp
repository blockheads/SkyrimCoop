#include <Messages/AdmissionMessages.h>
#include <PartySize.h>
#include <Values/GameVersions.h>
#include <Wire/Archive.h>
#include <algorithm>
#include <copy/rules/Population.h>
#include <game/NetworkGame.h>
#include <join/SteamRoom.h>
#include <join/rules/Compatibility.h>
#include <join/rules/Picker.h>
#include <limits>
#include <network/LoopbackPort.h>

namespace Coop
{
namespace
{
constexpr PlayerId kHost{1};
constexpr uint64_t kHandshakeMs = 15000;

using Payloads::Answer;
using Payloads::Choice;
using Payloads::Hello;
using Payloads::Refusal;

std::string DescribeRefusal(const Answer& aAnswer)
{
    switch (aAnswer.reason)
    {
    case Refusal::Protocol:
        return "Install the same SkyrimCoop version as the host.";
    case Refusal::Incompatible:
        return aAnswer.mismatch;
    case Refusal::Unavailable:
        return "This character is unavailable. Choose another character.";
    case Refusal::Occupied:
        return "This character is already playing or cannot enter the host's world.";
    case Refusal::Busy:
        return "The host is loading or the party is full. Try joining again.";
    case Refusal::TimedOut:
        return "The host did not finish the join in time.";
    case Refusal::None:
        break;
    }
    return {};
}

bool Read(std::span<const uint8_t> aData, auto& aMessage)
{
    if (aData.size() > size_t{8} * 1024 * 1024)
        return false;
    Wire::Buffer::Reader reader(aData);
    Wire::Read(reader, aMessage);
    return !reader.Failed() && reader.BitsLeft() < 8 && aMessage.version == kProtocol;
}

ActorLife Body(PlayerId aPlayer)
{
    return {PlayerSubject(aPlayer), LifeId{1}};
}
} // namespace

NetworkGame::NetworkGame(GamePorts aPorts, LocalInstall aInstall, SteamRoom& aRoom)
    : NetworkGame(aPorts, std::move(aInstall), [&aRoom](uint16_t aPort) { return aRoom.Account(aPort); })
{
}

NetworkGame::NetworkGame(GamePorts aPorts, LocalInstall aInstall, AccountLookup aAccount)
    : m_ports(aPorts), m_install(std::move(aInstall)), m_account(std::move(aAccount))
{
}

NetworkGame::~NetworkGame()
{
    Close();
}

uint16_t NetworkGame::Host(WorldId aWorld, Character aLocal, const WorldSave* apSaved)
{
    if (!Closed())
        return 0;
    m_problem = "Could not host this game. Load a character and try again.";
    if (aWorld == WorldId{})
        return 0;
    auto link = Net::MakeLink();
    const auto port = link->ListenLocal(kMaxPartyPlayers - 1);
    if (!port)
        return 0;
    auto game = std::make_unique<Game>(aWorld, kHost, kHost, Body(kHost), m_ports);
    aLocal.body = Body(kHost);
    if (!game->OpenHost(aLocal, apSaved))
        return 0;
    m_bag = std::move(aLocal.bag);
    m_problem.clear();
    m_link = std::move(link);
    m_game = std::move(game);
    m_input = std::make_shared<GameInput>();
    m_resuming = true;
    return port;
}

uint16_t NetworkGame::OpenGuest()
{
    if (!Closed())
        return 0;
    auto link = Net::MakeLink();
    const auto port = link->ListenLocal(1);
    if (!port)
    {
        m_problem = "Could not bind the local ENet port.";
        return 0;
    }
    m_problem.clear();
    m_link = std::move(link);
    m_input = std::make_shared<GameInput>();
    return port;
}

bool NetworkGame::Connect(uint16_t aPort)
{
    if (!aPort || m_server || m_game || (!m_link && !OpenGuest()))
        return false;
    m_server = m_link->Connect(Net::LoopbackAddress(aPort));
    if (!m_server)
    {
        Close("Could not connect to the host through Steam. Ask for another invite.");
        return false;
    }
    return true;
}

bool NetworkGame::InParty() const
{
    if (!Playing())
        return false;
    return !m_server || m_game->Entry().phase == EntryPhase::Ready;
}

uint64_t NetworkGame::Account(Peer aPeer) const
{
    return m_account ? m_account(m_link->PeerPort(aPeer)) : 0;
}

bool NetworkGame::Start(Peer aPeer)
{
    if (m_game)
        return !m_server;
    if (aPeer != m_server)
        return false;
    return Send(aPeer, Wire::ToBytes(Hello{kProtocol, m_install}), true);
}

bool NetworkGame::Choose(const Selection& aChoice)
{
    if (!m_offer || aChoice.offered != m_offer->world || !Connecting() || !m_server)
        return false;
    if (!Send(m_server, Wire::ToBytes(Choice{kProtocol, aChoice}), true))
        return false;
    m_offer.reset();
    return true;
}

bool NetworkGame::Refuse(Peer aPeer, Refusal aReason, std::string aMismatch)
{
    const Answer answer{.reason = aReason, .mismatch = std::move(aMismatch)};
    m_notification = DescribeRefusal(answer);
    const bool sent = Send(aPeer, Wire::ToBytes(answer), true);
    m_link->Disconnect(aPeer, 1, sent);
    m_waiting.erase(aPeer);
    return true;
}

bool NetworkGame::OfferCharacters(Peer aPeer, Pending& aJoin)
{
    aJoin.selected.reset();
    aJoin.deadline = UINT64_MAX;
    Catalogue catalogue{m_game->World(), m_game->Story()};
    for (const auto& saved : m_game->SavedCharacters(aJoin.account))
    {
        if (auto label = DescribeCharacter(saved))
            catalogue.records.push_back(std::move(*label));
        if (catalogue.records.size() == 256)
            break;
    }
    return Send(aPeer, Wire::ToBytes(Answer{.catalogue = std::move(catalogue)}), true);
}

bool NetworkGame::Admit(Peer aPeer, Pending& aJoin)
{
    if (!m_nextPlayer || !aJoin.selected || Account(aPeer) != aJoin.account)
        return false;
    const auto& choice = *aJoin.selected;
    if (choice.offered != m_game->World())
        return OfferCharacters(aPeer, aJoin);
    const PlayerId player{m_nextPlayer};
    auto record = Identify(choice, aJoin.account, Body(player), m_game->SavedCharacters(aJoin.account));
    if (!record)
        return Refuse(aPeer, Refusal::Unavailable);
    const auto preview = m_game->Preview(*record);
    if (!preview)
        return Refuse(aPeer, Refusal::Occupied);
    if (DescribeCharacter(*preview) != choice.shown)
        return OfferCharacters(aPeer, aJoin);
    if (!m_game->Enter(player, *record))
        return Refuse(aPeer, Refusal::Busy);
    ++m_nextPlayer;
    return Assign(aPeer, player);
}

bool NetworkGame::Assign(Peer aPeer, PlayerId aPlayer)
{
    m_waiting.erase(aPeer);
    m_routes.emplace(aPeer, Route{aPlayer, m_game->Bind(aPlayer)});
    return Send(aPeer, Wire::ToBytes(Answer{.catalogue = {m_game->World(), m_game->Story()}, .seat = aPlayer}), true);
}

bool NetworkGame::Welcome(Peer aPeer, std::span<const uint8_t> aData)
{
    Answer answer;
    if (aPeer != m_server || !Read(aData, answer))
        return false;
    if (answer.reason != Refusal::None)
    {
        m_problem = DescribeRefusal(answer);
        return false;
    }
    if (answer.catalogue.world == WorldId{} || answer.catalogue.story == StoryId{})
        return false;
    if (answer.seat == PlayerId{})
    {
        m_offer = std::move(answer.catalogue);
        return true;
    }
    if (answer.seat <= kHost || m_offer)
        return false;
    m_waiting.erase(aPeer);
    m_game = std::make_unique<Game>(answer.catalogue.world, answer.seat, kHost, Body(answer.seat), m_ports);
    m_routes.emplace(aPeer, Route{kHost, m_game->Bind(kHost)});
    m_resuming = false;
    m_game->WaitForEntry();
    return true;
}

bool NetworkGame::Handshake(Peer aPeer, std::span<const uint8_t> aBytes, uint64_t aNow)
{
    const auto it = m_waiting.find(aPeer);
    if (it == m_waiting.end())
        return false;
    auto& join = it->second;
    if (m_server)
    {
        join.deadline = UINT64_MAX; // An authenticated player can stay in character creation.
        return Welcome(aPeer, aBytes);
    }
    if (!m_game)
        return false;
    if (!join.account)
    {
        Hello hello;
        if (!Read(aBytes, hello))
            return Refuse(aPeer, Refusal::Protocol);
        join.account = Account(aPeer);
        if (!join.account)
            return false;
        if (const auto mismatch = CompareGames(m_install.View(), hello.install.View()))
            return Refuse(aPeer, Refusal::Incompatible, DescribeMismatch(*mismatch));
        join.deadline = UINT64_MAX; // An authenticated player can stay in character creation.
        return OfferCharacters(aPeer, join);
    }
    Choice choice;
    if (!Read(aBytes, choice) || join.selected)
        return false;
    join.deadline = aNow + 180000;
    join.selected = std::move(choice.selection);
    return true;
}

bool NetworkGame::Send(Peer aPeer, const std::string& aBytes, bool aReliable)
{
    return aBytes.size() <= std::numeric_limits<uint32_t>::max() &&
           m_link->Send(aPeer, aBytes.data(), static_cast<uint32_t>(aBytes.size()), aReliable);
}

void NetworkGame::Drop(Peer aPeer)
{
    m_waiting.erase(aPeer);
    if (aPeer == m_server)
        return Fail("The connection to the host ended.");
    if (const auto route = m_routes.extract(aPeer))
        m_game->Leave(route.mapped().player);
}

void NetworkGame::Poll(uint64_t aNow)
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
            m_waiting[peer] = Pending{aNow + kHandshakeMs};
            if (Start(peer))
                continue;
        }
        else if (const auto route = m_routes.find(peer); route != m_routes.end())
        {
            route->second.incoming.Receive({event.Data.begin(), event.Data.end()});
            continue;
        }
        else if (Handshake(peer, event.Data, aNow))
            continue;
        m_link->Disconnect(peer, 1);
        Drop(peer);
    }
    while (!m_waiting.empty())
    {
        const auto expired =
            std::ranges::find_if(m_waiting, [aNow](const auto& aRow) { return aRow.second.deadline <= aNow; });
        if (expired == m_waiting.end())
            break;
        if (expired->first == m_server)
            return Fail("The host did not finish the join in time.");
        m_link->Disconnect(expired->first, 1);
        Drop(expired->first);
    }
    if (!m_game || m_server || !m_game->CanReceivePlayer())
        return;
    const auto next =
        std::ranges::find_if(m_waiting, [](const auto& aRow) { return aRow.second.selected.has_value(); });
    if (next != m_waiting.end())
    {
        const auto peer = next->first;
        if (!Admit(peer, next->second))
        {
            m_link->Disconnect(peer, 1);
            Drop(peer);
        }
    }
}

void NetworkGame::Lost(uint16_t aPort, std::string aReason)
{
    if (!m_link)
        return;
    if (m_server)
        return Fail(std::move(aReason));
    for (const auto& [peer, route] : m_routes)
        if (m_link->PeerPort(peer) == aPort)
        {
            m_link->Reset(peer);
            return Drop(peer);
        }
    for (const auto& [peer, waiting] : m_waiting)
        if (m_link->PeerPort(peer) == aPort)
        {
            m_link->Reset(peer);
            return Drop(peer);
        }
}

void NetworkGame::Fail(std::string aReason)
{
    if (m_problem.empty())
        m_problem = std::move(aReason);
    Close();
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

void NetworkGame::Flush()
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
                if (m_observer)
                    m_observer(m_server != 0, packet.bytes);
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

void NetworkGame::Update(uint64_t aNow)
{
    if (!m_link)
        return;
    const bool replacing = Replacing();
    if (!m_link)
        return;
    Poll(aNow);
    if (!m_link)
        return;
    if (m_game)
    {
        const auto world = m_game->World();
        if (!replacing && InParty())
            m_input->Deliver(*m_game, !m_resuming);
        m_game->UpdateAt(aNow);
        if (m_game->World() != world || (replacing && m_game->Loading() == LoadResult::Loaded))
        {
            m_input->replaced = true;
            m_input = std::make_shared<GameInput>();
        }
    }
    Flush();
    if (!m_game || !m_server || InParty())
        return;
    if (!m_game->LoadProblem().empty())
        return Fail(std::string(m_game->LoadProblem()));
    switch (m_game->Entry().phase)
    {
    case EntryPhase::Refused:
        return Fail("Skyrim refused to save or load the party's world.");
    case EntryPhase::Failed:
        return Fail("Skyrim could not load the party's world.");
    case EntryPhase::TimedOut:
        return Fail("The host could not finish saving the world in time.");
    default:
        break;
    }
}

void NetworkGame::BetweenFrames()
{
    static_cast<void>(Replacing());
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

void NetworkGame::Close(std::string aProblem)
{
    if (!aProblem.empty() && m_problem.empty())
        m_problem = std::move(aProblem);
    m_notification.clear();
    if (!m_link)
        return;
    m_worldReplaced = m_input->replaced.load();
    m_input->replaced = true;
    for (const auto& [peer, route] : m_routes)
        m_link->Disconnect(peer, 0);
    for (const auto& [peer, deadline] : m_waiting)
        m_link->Disconnect(peer, 0);
    m_link->Flush();
    m_offer.reset();
    m_waiting.clear();
    m_routes.clear();
    m_input.reset();
    m_server = 0;
    m_link.reset();
}
} // namespace Coop
