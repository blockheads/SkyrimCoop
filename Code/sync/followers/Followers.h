#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <followers/FollowerPort.h>
#include <party/ActivityTypes.h>
#include <travel/TravelTypes.h>

namespace Coop
{
class Followers
{
  public:
    Followers(Session& aSession, FollowerPort* apPort) : m_session(aSession), m_port(apPort)
    {
    }
    void Press(ActorLife aPlayer, ActorLife aTarget);
    void OnNotice(GameLoop, const NotifyMessage& aNotice);
    [[nodiscard]] const PartyFollower* FindMember(ActorLife aBody) const;
    [[nodiscard]] const auto& Members() const
    {
        return m_members;
    }

  private:
    void Remove(ActorLife aBody);
    Session& m_session;
    FollowerPort* m_port;
    uint64_t m_number{};
    std::map<SubjectId, PartyFollower> m_members;
};

class HostFollowers
{
  public:
    explicit HostFollowers(Session& aSession, FollowerPort* apPort)
        : m_world(aSession.World()), m_host(aSession.Local()), m_out(aSession), m_port(apPort)
    {
    }
    void WriteSnapshot(PlayerId aPlayer);
    void Save(WorldSave& aRecords) const;
    void Restore(const WorldSave& aRecords);
    void Changed(FollowerEvent aEvent);
    void Press(const FollowerRequest& aRequest, ActorFacts aPlayer, ActorFacts aTarget);
    void Ride(ActorLife aDriver, ActorLife aHorse, bool aBegin);
    void Departing(const TravelSignal& aSignal);
    void Landed(ActionId aTrip, const Destination& aPlace);
    // True when the party archive needs fresh bytes.
    [[nodiscard]] bool BetweenFrames(GameLoop, std::span<const ActorSource> aSources,
                                     std::span<const ActorSource> aTeammates, std::span<Leader> aParty, uint64_t aNow);
    void Shutdown(GameLoop, bool aReplaced);

  private:
    struct Member
    {
        CompanionRef ref;
        CharacterId prefers{};
        uint32_t package{};
        FollowRetry retry;
    };
    struct Pursuit
    {
        CompanionRef ref;
        uint32_t package{};
        FollowRetry retry;
        ActorLife chosen;
    };
    struct Arrival
    {
        CompanionRef ref;
        Destination spot;
    };
    struct Trip
    {
        ActionId id{};
        std::map<uint32_t, Arrival> members;
        std::optional<Destination> landed;
        uint64_t until{};
    };
    void Observe(const CompanionScene& aScene, std::span<const Leader> aParty);
    void Orders(const CompanionScene& aScene, std::span<const Leader> aParty);
    void Follow(const CompanionScene& aScene, std::span<const Leader> aParty, uint64_t aNow);
    void Horses(const CompanionScene& aScene, std::span<const Leader> aParty);
    void HoldHorses();
    void Travel(const CompanionScene& aScene, uint64_t aNow);
    void Send(std::map<SubjectId, PartyFollower> aNext);

    WorldId m_world;
    PlayerId m_host;
    HostOutput m_out;
    FollowerPort* m_port;
    std::map<uint32_t, Member> m_members;
    std::map<uint32_t, Pursuit> m_story;
    uint64_t m_checkStory{}; // While a story Follow exists, recheck its handle and package every two seconds.
    std::map<CharacterId, CompanionRef> m_horses;
    std::map<uint32_t, CompanionRef> m_held; // what the port keeps in memory, by form
    std::vector<std::pair<ActorLife, ActorLife>> m_rides;
    std::map<SubjectId, ActorLife> m_ridden;
    std::map<SubjectId, PartyFollower> m_shown;
    FollowTargets m_targets;
    std::vector<FollowerEvent> m_events;
    std::vector<FollowerRequest> m_presses;
    std::map<PlayerId, uint64_t> m_numbers;
    std::optional<TravelSignal> m_departure;
    Trip m_trip;
    std::vector<Leader> m_party;
    std::vector<ActorSource> m_teammates;
    bool m_changed{};
};
} // namespace Coop
