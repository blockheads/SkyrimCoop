#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <span>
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
    void MoveGuest(GameLoop, const GuestMove& aMove);
    void Observe(GameLoop, PlayerId aPlayer, ActorLife aBody, bool aAlive, const std::optional<Location>& aPlace);
    void Decline(GameLoop, PlayerId aSender, const TravelRequest& aRequest);
    [[nodiscard]] TravelEffect OnRequest(GameLoop, PlayerId aSender, const TravelRequest& aRequest, uint64_t aNow,
                                         std::span<const PlayerId> aFighting);
    [[nodiscard]] bool Checking() const
    {
        return m_check.has_value();
    }
    [[nodiscard]] bool InTransit(PlayerId aPlayer) const;
    [[nodiscard]] std::optional<Destination> SettledAt(PlayerId aPlayer) const;
    [[nodiscard]] std::optional<ReturnTrip> Returning(PlayerId aPlayer) const;
    void ReturnTo(GameLoop, PlayerId aPlayer, const Journey& aMove, uint64_t aNow);
    void CancelReturn(GameLoop, PlayerId aPlayer, ActionId aTrip);
    void BetweenFrames(GameLoop, TravelPort& aPort, uint64_t aNow, std::span<const PlayerId> aFighting);

  private:
    struct Member
    {
        Traveler player;
        bool joining{};
        uint64_t last{};
        std::optional<Location> sample;
        Leash leash;
        ActionId moving{}, recall{}, deed{};
        std::optional<ReturnTrip> returning;
        // A return dropped here may still land on its owner's game, which then stands up (Deaths::Landed).
        std::optional<Journey> dropped;
        uint64_t since{};
        void DropReturn()
        {
            if (returning && !returning->landed)
                dropped = returning->move;
            returning.reset();
        }
    };
    struct Check
    {
        Journey trip;
        uint64_t since{};
        std::map<PlayerId, ActorLife> waiting;
    };
    void Depart(PlayerId aLeader, const TravelRequest& aRequest, uint64_t aNow, std::span<const PlayerId> aFighting);
    void ResolveCheck(uint64_t aNow, std::span<const PlayerId> aFighting);
    void Start(Journey aTrip);
    void Refuse(PlayerId aBlocker, TravelBlock aReason);
    [[nodiscard]] TravelEffect Arrive(PlayerId aPlayer, Member& aMember, const TravelRequest& aReport);
    void ClearWarning(PlayerId aPlayer, Member& aMember, bool aBack = false);
    void KeepTogether(PlayerId aPlayer, Member& aMember, const Member& aHost, uint64_t aNow);
    HostOutput m_out;
    PlayerId m_host;
    std::map<PlayerId, Member> m_players;
    std::optional<Check> m_check;
    std::optional<Journey> m_trip;
    ActionId m_story{};
    Landscape m_map;
    SubjectId m_center{};
    uint32_t m_space{};
    bool m_leash{true};
    std::optional<uint64_t> m_refresh;
};
} // namespace Coop
