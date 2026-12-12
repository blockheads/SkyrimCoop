#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <party/ActivityTypes.h>
#include <time/TimePort.h>
#include <vector>

namespace Coop
{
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
    [[nodiscard]] bool OnRequest(GameLoop, PlayerId aSender, const RequestMessage& aRequest);
    // Called only for an accepted trip, with the leader's increasing trip number in this world.
    void Travel(GameLoop, PlayerId aLeader, uint64_t aTrip, float aHours);
    void BetweenFrames(GameLoop, TimePort& aPort, uint64_t aNow);

  private:
    void Rates();
    void Request(PlayerId aSender, const RestInput& aRequest);
    void Countdown(RestState& rest, std::optional<RestCounter> aCounter, const TimeModel& aCalendar, uint64_t aNow);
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
