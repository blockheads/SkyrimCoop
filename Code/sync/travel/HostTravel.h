#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <string_view>
#include <travel/TravelPort.h>

namespace Coop
{
struct TravelEffect
{
    bool landed{};
    std::string_view command;
    float hours{};
};

class HostTravel
{
  public:
    explicit HostTravel(Session& aSession) : m_out(aSession), m_host(aSession.Local())
    {
    }
    void Join(GameLoop, PlayerId aPlayer, ActorLife aBody, bool aAlive, bool aAtHost);
    void Leave(GameLoop, PlayerId aPlayer);
    void Observe(GameLoop, PlayerId aPlayer, ActorLife aBody, bool aAlive, const std::optional<Location>& aPlace);
    [[nodiscard]] TravelEffect OnRequest(GameLoop, PlayerId aSender, const TravelRequest& aRequest, uint64_t aNow);
    void BetweenFrames(GameLoop, TravelPort& aPort, uint64_t aNow);

  private:
    struct Member
    {
        Traveler player;
        bool joining{};
        uint64_t last{};
        std::optional<Location> sample;
        Leash leash;
        ActionId moving{}, recall{};
        uint64_t since{};
    };
    struct Check
    {
        Journey trip;
        uint64_t since{};
        std::map<PlayerId, ActorLife> waiting;
    };
    void Depart(PlayerId aLeader, const TravelRequest& aRequest, uint64_t aNow);
    void Start(Journey aTrip, uint64_t aNow);
    void Refuse(PlayerId aBlocker, TravelBlock aReason);
    [[nodiscard]] TravelEffect Arrive(PlayerId aPlayer, Member& aMember, const TravelRequest& aReport);
    void ClearWarning(PlayerId aPlayer, Member& aMember, bool aBack = false);
    void KeepTogether(PlayerId aPlayer, Member& aMember, const Member& aHost, uint64_t aNow);
    HostOutput m_out;
    PlayerId m_host;
    std::map<PlayerId, Member> m_players;
    std::optional<Check> m_check;
    std::optional<Journey> m_trip;
    Landscape m_map;
    SubjectId m_center{};
    uint32_t m_space{};
    bool m_leash{true};
    std::optional<uint64_t> m_refresh;
};
} // namespace Coop
