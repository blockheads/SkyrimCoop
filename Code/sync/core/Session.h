#pragma once
#include <Values/Identity.h>
#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

struct RequestMessage;
struct NotifyMessage;
struct RequestPose;
struct NotifyPose;
struct RequestActorSample;
struct NotifyActorSample;
struct RequestBodySample;
struct NotifyBodySample;

namespace Coop
{
struct Packet
{
    PlayerId destination;
    std::string bytes;
    bool reliable;
};

struct Inbox;

// Bind once at authentication. A packet carries no sender field.
class Connection
{
  public:
    void Receive(std::string aBytes) const;

  private:
    friend class Session;
    Connection(std::weak_ptr<Inbox> aInbox, PlayerId aSender) : m_inbox(std::move(aInbox)), m_sender(aSender)
    {
    }
    std::weak_ptr<Inbox> m_inbox;
    PlayerId m_sender;
};

struct Delivery
{
    PlayerId sender;
    std::unique_ptr<RequestMessage> request;
    std::unique_ptr<NotifyMessage> notice;
};

class Session
{
  public:
    Session(WorldId aWorld, PlayerId aLocal, PlayerId aHost);
    ~Session() = default;
    Session(Session&&) = delete;
    Session& operator=(Session&&) = delete;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    [[nodiscard]] PlayerId Local() const
    {
        return m_local;
    }
    [[nodiscard]] WorldId World() const
    {
        return m_world;
    }
    // Serial inputs with immediate native effects check this before calling their port.
    [[nodiscard]] bool AcceptingInput() const
    {
        return m_playing;
    }
    void SetPlaying(bool aPlaying)
    {
        m_playing = aPlaying;
    }
    void WaitForHostLoad()
    {
        m_playing = false;
        m_chatOnly = true;
    }
    [[nodiscard]] bool ChatOnly() const
    {
        return m_chatOnly;
    }
    void ContinueConnections(Session& aPrevious);
    [[nodiscard]] bool Admit(PlayerId aPlayer);
    // An authenticated arrival can acknowledge installation but cannot submit gameplay.
    [[nodiscard]] bool Reserve(PlayerId aPlayer, bool aChatOnly = false);
    void Retain(PlayerId aPlayer);
    void Activate(PlayerId aPlayer);
    void Leave(PlayerId aPlayer);
    [[nodiscard]] Connection Bind(PlayerId aSender) const;
    [[nodiscard]] std::vector<Delivery> Drain();
    [[nodiscard]] std::vector<Packet> Outgoing();
    void Send(const RequestMessage& aRequest);
    void SendPose(const RequestPose& aPose);
    void SendPose(const RequestActorSample& aPose);
    void SendPose(const RequestBodySample& aPose);

  private:
    friend class HostOutput;
    void SendNewest(const RequestMessage& aSample);
    [[nodiscard]] bool Available(PlayerId aPlayer) const;
    void Route(PlayerId aTo, std::string aBytes, bool aReliable);
    WorldId m_world;
    PlayerId m_local;
    PlayerId m_host;
    std::set<PlayerId> m_members;
    struct Pending
    {
        bool chatOnly{};
        bool retaining{};
        std::vector<Packet> changes;
    };
    std::map<PlayerId, Pending> m_arriving;
    std::set<PlayerId> m_retired;
    std::shared_ptr<Inbox> m_inbox;
    std::vector<Packet> m_packets;
    bool m_playing{true};
    bool m_chatOnly{};
    uint64_t m_nextAction{};
};

// One world-stamped motion message, shared by all of this sample's recipients.
class BodyPacket
{
  public:
    [[nodiscard]] size_t Size() const
    {
        return m_bytes.size();
    }

  private:
    friend class HostOutput;
    std::string m_bytes;
};

class HostOutput
{
  public:
    explicit HostOutput(Session& aSession) : m_session(aSession)
    {
    }
    [[nodiscard]] ActionId NewAction()
    {
        return ActionId{++m_session.m_nextAction};
    }
    void SendTo(PlayerId aTo, const NotifyMessage& aNotice);
    void Reject(PlayerId aTo, const NotifyMessage& aReason);
    // Publish retains durable changes for arrivals. Broadcast reaches only games already playing.
    void Publish(const NotifyMessage& aChange);
    void Broadcast(const NotifyMessage& aNotice, PlayerId aExcept = {});
    // Roster changes and typed chat also reach seats waiting for the host to load.
    void Announce(const NotifyMessage& aNotice, PlayerId aExcept = {});
    void RelayPose(const NotifyPose& aPose);
    void RelayPose(const NotifyActorSample& aPose);
    void RelayPose(const NotifyBodySample& aPose, PlayerId aWriter);
    [[nodiscard]] BodyPacket PackBody(const NotifyBodySample& aPose) const;
    bool SendBodyTo(PlayerId aTo, const BodyPacket& aPacket);

  private:
    void Distribute(const std::string& aBytes, bool aReliable, PlayerId aExcept = {});
    Session& m_session;
};
} // namespace Coop
