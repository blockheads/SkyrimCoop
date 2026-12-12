#pragma once
#include <core/GameLoop.h>
#include <core/Session.h>
#include <time/TimePort.h>
#include <variant>
#include <vector>

namespace Coop
{
class PartyTime
{
  public:
    PartyTime(Session& aSession, PlayerId aHost, TimePort* apPort)
        : m_session(aSession), m_guest(aSession.Local() != aHost), m_port(apPort)
    {
    }
    void CastWeather(const WeatherSpell& aSpell);
    void Choose(RestChoice aChoice);
    void Cancel();
    void OnNotice(GameLoop, const NotifyMessage& aNotice, uint64_t aNow);
    void BetweenFrames(GameLoop, uint64_t aNow);

  private:
    void Observe(const LocalTime& aLocal);
    void Apply(const RestState& aNotice, uint64_t aNow);
    void Watch(ItemWindow aWindow, std::optional<MenuWatch>& aWatch);
    Session& m_session;
    bool m_guest;
    TimePort* m_port;
    std::optional<uint32_t> m_region;
    uint32_t m_weather{};
    float m_limit{1.f};
    float m_reported{};
    bool m_combat{};
    std::optional<ClockAnchor> m_anchor;
    std::optional<MenuWatch> m_container;
    std::optional<MenuWatch> m_barter;
    uint64_t m_next{};
    uint64_t m_pending{};
    std::vector<std::variant<RestState, ClockAnchor>> m_reports;
    std::optional<RestState> m_rest;
    bool m_ready{};
    bool m_started{};
    uint32_t m_remaining{};
};
} // namespace Coop
