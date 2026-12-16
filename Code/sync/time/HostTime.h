#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <party/ActivityTypes.h>
#include <span>
#include <string>
#include <string_view>
#include <time/TimePort.h>
#include <vector>

namespace Coop
{
struct RestRefusal
{
    PlayerId starter{};
    std::string_view reason; // Always a string literal. A refusal may wait for the next frame.
};

class HostTime
{
  public:
    explicit HostTime(Session& aSession) : m_host(aSession.Local()), m_out(aSession)
    {
    }
    void Join(GameLoop, PlayerId aPlayer);
    void Leave(GameLoop, PlayerId aPlayer);
    void Interrupt(GameLoop);
    void RecordedSheet(GameLoop, PlayerId aPlayer);
    [[nodiscard]] float PlayedSinceSheet(PlayerId aPlayer) const;
    void CastWeather(GameLoop, PlayerId aSender, const WeatherSpell& aSpell, const ActorFacts& aCaster);
    void ReportClock(GameLoop, PlayerId aSender, ActorLife aBody, float aRate, bool aCombat);
    void ReportRegion(GameLoop, PlayerId aSender, uint32_t aRegion);
    [[nodiscard]] std::string Command(GameLoop, PlayerId aSender, uint32_t aMinutes, uint32_t aWeather);
    [[nodiscard]] RestRefusal RequestRest(GameLoop, PlayerId aSender, const RestInput& aRequest,
                                          std::span<const RestActor> aActors);
    [[nodiscard]] bool Opening() const
    {
        return m_rest && m_rest->phase == RestPhase::Opening;
    }
    // Called only for an accepted trip, with the leader's increasing trip number in this world.
    void Travel(GameLoop, PlayerId aLeader, uint64_t aTrip, float aHours);
    [[nodiscard]] RestRefusal BetweenFrames(GameLoop, TimePort& aPort, uint64_t aNow,
                                            std::span<const RestActor> aActors);

  private:
    void Rates();
    [[nodiscard]] RestRefusal Countdown(RestState& rest, std::optional<RestCounter> aCounter,
                                       const TimeModel& aCalendar, uint64_t aNow, std::span<const RestActor> aActors);
    void Weather(TimePort& aPort, const SkyView& aSky);
    PlayerId m_host;
    HostOutput m_out;
    ClockParty m_players;
    std::optional<float> m_processSeconds;
    double m_playedSeconds{};
    std::optional<ClockAnchor> m_anchor;
    std::optional<RestState> m_rest;
    bool m_opened{};
    bool m_interrupted{};
    uint64_t m_since{};
    uint64_t m_nextStep{};
    std::optional<uint32_t> m_minutes;
    std::vector<WeatherSpell> m_weather;
    std::vector<float> m_trips;
};
} // namespace Coop
