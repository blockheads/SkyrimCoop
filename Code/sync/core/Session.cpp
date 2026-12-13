#include <PartySize.h>
#include <Wire/NotifyMessageFactory.h>
#include <Wire/RequestMessageFactory.h>
#include <algorithm>
#include <core/Session.h>
#include <iterator>
#include <mutex>
#include <span>
#include <utility>

namespace Coop
{
namespace
{
bool AllowedBeforeEntry(bool aChatOnly, auto aCode)
{
    if (aChatOnly)
        return aCode == kRequestChatLine;
    return aCode == kRequestEntry || aCode == kSaveHeldRequest;
}

struct Incoming
{
    PlayerId sender;
    std::string bytes;
};

std::string Encode(WorldId aWorld, const auto& aMessage)
{
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    Wire::Write(writer, aWorld);
    aMessage.Serialize(writer);
    return buffer.ToString(writer.Size());
}
} // namespace

struct Inbox
{
    std::mutex mutex;
    std::vector<Incoming> arrivals;

    std::vector<Incoming> Take()
    {
        std::lock_guard lock(mutex);
        return std::exchange(arrivals, {});
    }

    void Prepend(std::span<Incoming> aBatch)
    {
        if (aBatch.empty())
            return;
        std::lock_guard lock(mutex);
        arrivals.insert(arrivals.begin(), std::make_move_iterator(aBatch.begin()),
                        std::make_move_iterator(aBatch.end()));
    }
};

void Connection::Receive(std::string aBytes) const
{
    if (const auto inbox = m_inbox.lock())
    {
        std::lock_guard lock(inbox->mutex);
        inbox->arrivals.push_back({m_sender, std::move(aBytes)});
    }
}

Session::Session(WorldId aWorld, PlayerId aLocal, PlayerId aHost)
    : m_world(aWorld), m_local(aLocal), m_host(aHost), m_inbox(std::make_shared<Inbox>())
{
}

void Session::ContinueConnections(Session& aPrevious)
{
    // Transport binds once. Deliver this world's local join notices before reading
    // queued traffic on the old connection. Drain drops packets for the old world.
    auto initial = m_inbox->Take();
    aPrevious.m_inbox->Prepend(initial);
    m_inbox.swap(aPrevious.m_inbox);
    m_retired = std::move(aPrevious.m_retired);
}

bool Session::Available(PlayerId aPlayer) const
{
    return m_local == m_host && (aPlayer == m_host || m_members.contains(m_host)) && aPlayer != PlayerId{} &&
           !m_retired.contains(aPlayer) && m_members.size() + m_arriving.size() < kMaxPartyPlayers &&
           !m_members.contains(aPlayer) && !m_arriving.contains(aPlayer);
}

bool Session::Admit(PlayerId aPlayer)
{
    return Available(aPlayer) && m_members.insert(aPlayer).second;
}

bool Session::Reserve(PlayerId aPlayer, bool aChatOnly)
{
    return aPlayer != m_host && Available(aPlayer) && m_arriving.try_emplace(aPlayer, Pending{aChatOnly}).second;
}

void Session::Retain(PlayerId aPlayer)
{
    m_arriving.at(aPlayer).retaining = true;
}

void Session::Activate(PlayerId aPlayer)
{
    const auto pending = m_arriving.extract(aPlayer);
    if (pending.empty())
        return;
    m_members.insert(aPlayer);
    for (auto& packet : pending.mapped().changes)
        m_packets.push_back(std::move(packet));
}

void Session::Leave(PlayerId aPlayer)
{
    m_members.erase(aPlayer);
    m_arriving.erase(aPlayer);
    m_retired.insert(aPlayer);
    std::erase_if(m_packets, [aPlayer](const Packet& aPacket) { return aPacket.destination == aPlayer; });
}

Connection Session::Bind(PlayerId aSender) const
{
    if (aSender == m_local ||
        (m_local == m_host ? !m_members.contains(aSender) && !m_arriving.contains(aSender) : aSender != m_host))
        return {{}, aSender};
    return {m_inbox, aSender};
}

std::vector<Delivery> Session::Drain()
{
    auto batch = m_inbox->Take();
    std::vector<Delivery> result;
    std::span remaining{batch};
    while (!remaining.empty())
    {
        const auto& entry = remaining.front();
        remaining = remaining.subspan(1);
        Wire::Buffer::Reader reader(entry.bytes);
        WorldId world{};
        Wire::Read(reader, world);
        if (world != m_world || reader.Failed())
            continue;
        Delivery message{entry.sender};
        if (m_local == m_host && entry.sender != PlayerId{})
        {
            if (!m_members.contains(entry.sender) && !m_arriving.contains(entry.sender))
                continue;
            message.request = RequestMessageFactory{}.Extract(reader);
            if (const auto pending = m_arriving.find(entry.sender); pending != m_arriving.end() && message.request)
            {
                if (!AllowedBeforeEntry(pending->second.chatOnly, message.request->GetOpcode()))
                    continue;
            }
        }
        else
            message.notice = NotifyMessageFactory{}.Extract(reader);
        if ((!message.request && !message.notice) || reader.BitsLeft() >= 8)
            continue;
        result.push_back(std::move(message));
        const auto& notice = result.back().notice;
        if (m_local != m_host && notice && notice->GetOpcode() == kNotifyReload && !remaining.empty())
        {
            // The next packet may be another transition, stamped with the replacement world.
            // Keep it ahead of later arrivals. If the reload is refused, the current session's
            // world check discards the replacement world's packets on the next drain.
            m_inbox->Prepend(remaining);
            break;
        }
    }
    return result;
}

std::vector<Packet> Session::Outgoing()
{
    return std::exchange(m_packets, {});
}

void Session::Route(PlayerId aTo, std::string aBytes, bool aReliable)
{
    if (aTo == m_local)
        Connection(m_inbox, PlayerId{}).Receive(std::move(aBytes));
    else
        m_packets.push_back({aTo, std::move(aBytes), aReliable});
}

void Session::Send(const RequestMessage& aRequest)
{
    if (!m_playing && !AllowedBeforeEntry(m_chatOnly, aRequest.GetOpcode()))
        return;
    auto bytes = Encode(m_world, aRequest);
    if (m_local == m_host)
        Connection(m_inbox, m_local).Receive(std::move(bytes));
    else
        Route(m_host, std::move(bytes), true);
}

void Session::SendPose(const RequestPose& aPose)
{
    if (!m_playing)
        return;
    if (m_local == m_host)
        return Send(aPose);
    Route(m_host, Encode(m_world, aPose), false);
}

void Session::SendPose(const RequestActorSample& aPose)
{
    if (!m_playing)
        return;
    if (m_local == m_host)
        return Send(aPose);
    Route(m_host, Encode(m_world, aPose), false);
}

void Session::SendPose(const RequestBodySample& aPose)
{
    if (!m_playing)
        return;
    if (m_local == m_host)
        return Send(aPose);
    Route(m_host, Encode(m_world, aPose), false);
}

void HostOutput::SendTo(PlayerId aTo, const NotifyMessage& aNotice)
{
    if (m_session.m_members.contains(aTo) || m_session.m_arriving.contains(aTo))
        m_session.Route(aTo, Encode(m_session.World(), aNotice), true);
}

void HostOutput::Reject(PlayerId aTo, const NotifyMessage& aReason)
{
    if (!m_session.m_arriving.contains(aTo))
        return;
    m_session.Leave(aTo);
    m_session.Route(aTo, Encode(m_session.World(), aReason), true);
}

void HostOutput::Distribute(const std::string& aBytes, bool aReliable, PlayerId aExcept)
{
    for (const auto player : m_session.m_members)
        if (player != aExcept)
            m_session.Route(player, aBytes, aReliable);
}

void HostOutput::Publish(const NotifyMessage& aChange)
{
    const auto bytes = Encode(m_session.World(), aChange);
    Distribute(bytes, true);
    for (auto& [player, arrival] : m_session.m_arriving)
        if (arrival.retaining)
            arrival.changes.push_back({player, bytes, true});
}

void HostOutput::Broadcast(const NotifyMessage& aNotice, PlayerId aExcept)
{
    Distribute(Encode(m_session.World(), aNotice), true, aExcept);
}

void HostOutput::Announce(const NotifyMessage& aNotice, PlayerId aExcept)
{
    const auto bytes = Encode(m_session.World(), aNotice);
    Distribute(bytes, true, aExcept);
    for (const auto& [player, pending] : m_session.m_arriving)
        if (pending.chatOnly && player != aExcept)
            m_session.Route(player, bytes, true);
}

void HostOutput::RelayPose(const NotifyPose& aPose)
{
    Distribute(Encode(m_session.World(), aPose), false);
}

void HostOutput::RelayPose(const NotifyActorSample& aPose)
{
    Distribute(Encode(m_session.World(), aPose), false);
}

BodyPacket HostOutput::PackBody(const NotifyBodySample& aPose) const
{
    BodyPacket packet;
    packet.m_bytes = Encode(m_session.World(), aPose);
    return packet;
}

bool HostOutput::SendBodyTo(PlayerId aTo, const BodyPacket& aPacket)
{
    if (!m_session.m_members.contains(aTo) || aPacket.m_bytes.empty())
        return false;
    m_session.Route(aTo, aPacket.m_bytes, false);
    return true;
}

void HostOutput::RelayPose(const NotifyBodySample& aPose, PlayerId aWriter)
{
    Distribute(Encode(m_session.World(), aPose), false, aWriter);
}
} // namespace Coop
