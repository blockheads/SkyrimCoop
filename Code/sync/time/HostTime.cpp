#include <Messages/TimeMessages.h>
#include <algorithm>
#include <core/Lookup.h>
#include <time/HostTime.h>
#include <time/rules/Clock.h>
#include <time/rules/Rest.h>
#include <utility>

namespace Coop
{
void HostTime::Join(GameLoop, PlayerId aPlayer)
{
    if (!m_players.try_emplace(aPlayer).second)
        return;
    m_interrupted = m_rest.has_value();
    Rates();
    // Sample the joining frame, even when the last anchor would still be close enough for everyone else.
    m_anchor.reset();
}

void HostTime::Leave(GameLoop, PlayerId aPlayer)
{
    if (!m_players.erase(aPlayer))
        return;
    m_interrupted = m_rest.has_value();
    Rates();
}

void HostTime::RecordedSheet(GameLoop, PlayerId aPlayer)
{
    if (auto* member = Find(m_players, aPlayer))
        member->sheetAt.reset();
}

float HostTime::PlayedSinceSheet(PlayerId aPlayer) const
{
    const auto* member = Find(m_players, aPlayer);
    if (aPlayer == m_host || !member || !member->sheetAt)
        return 0;
    return static_cast<float>(m_playedSeconds - *member->sheetAt);
}

void HostTime::Interrupt(GameLoop)
{
    m_interrupted = m_rest.has_value();
}

void HostTime::Rates()
{
    for (auto& [player, clock] : m_players)
    {
        const float rate = SlowestOther(m_players, player);
        if (rate != clock.sentRate)
        {
            clock.sentRate = rate;
            m_out.SendTo(player, MessageFrom<NotifyTimeScale>({rate}));
        }
    }
}

bool HostTime::OnRequest(GameLoop, PlayerId aSender, const RequestMessage& aRequest)
{
    auto* member = Find(m_players, aSender);
    if (!member)
        return false;
    if (const auto* input = MessageAs<WaitRequest>(aRequest))
        Request(aSender, *input);
    else if (const auto* clock = MessageAs<TimeScaleRequest>(aRequest))
    {
        if (ValidRate(clock->rate))
        {
            member->localCombat = clock->combat ? m_world.actor(aSender).body : ActorLife{};
            member->rate = clock->rate;
            Rates();
        }
    }
    else if (const auto* region = MessageAs<WeatherRegionRequest>(aRequest))
    {
        if (member->region != region->region && (!region->region || StaticWeatherForm(region->region)))
        {
            member->region = region->region;
            member->sentWeather = 0;
        }
    }
    else if (const auto* set = MessageAs<SetTimeCommandRequest>(aRequest))
    {
        if (WeatherCommand(set->weather))
            m_weather.push_back({{}, set->weather, WeatherAction::Force});
        else if (!set->weather && set->minutes < 1440)
            m_minutes = set->minutes;
    }
    else
        return false;
    return true;
}

void HostTime::Travel(GameLoop, PlayerId aLeader, uint64_t aTrip, float aHours)
{
    auto* member = Find(m_players, aLeader);
    if (!member || !AdvanceTrip(m_host, aLeader, member->trip, aTrip, aHours))
        return;
    member->trip = aTrip;
    // 40445 also advances the leader's magic by the trip delta. MoveTo followers only change place.
    if (member->sheetAt && m_anchor)
        *member->sheetAt -= static_cast<double>(SkippedSeconds(aHours * 3600.f, m_anchor->calendar.TimeScale));
    m_trips.push_back(aHours);
}

void HostTime::ObserveCombat()
{
    for (auto& [player, member] : m_players)
        member.actor = m_world.actor(player);
}

void HostTime::Request(PlayerId aSender, const RestInput& aRequest)
{
    auto& member = m_players.at(aSender);
    if (aRequest.action == RestAction::Start)
        ObserveCombat();
    const auto reply = DecideRest(m_players, m_rest ? &*m_rest : nullptr, aSender, aRequest);
    switch (reply.action)
    {
    case RestDecision::Ignore:
        return;
    case RestDecision::Refuse:
        member.choice = aRequest.id;
        m_world.refuse(aSender, reply.refusal);
        return m_out.SendTo(aSender,
                            MessageFrom<NotifyWaitState>({{}, aSender, aRequest.id, 0, false, RestPhase::Refused}));
    case RestDecision::Open:
        member.choice = aRequest.id;
        for (auto& [_, player] : m_players)
            player.ready = false;
        m_rest =
            RestState{m_out.NewAction(),    aSender, aRequest.id, aRequest.hours, aRequest.sleep, RestPhase::Opening,
                      aRequest.hours * 3600};
        m_opened = m_interrupted = false;
        return;
    case RestDecision::Ready:
        member.ready = true;
        return;
    case RestDecision::Interrupt:
        m_interrupted = true;
        return;
    }
}

void HostTime::Countdown(RestState& rest, std::optional<RestCounter> aCounter, const TimeModel& aCalendar, uint64_t aNow)
{
    if (!m_opened)
        m_since = aNow;
    const auto before = rest.remaining;
    if (aCounter && aCounter->remaining < before)
    {
        rest.remaining = aCounter->remaining;
        m_nextStep = NextStepAt(aNow, before, rest.remaining);
        m_since = aNow;
    }
    if (rest.phase == RestPhase::Opening)
        ObserveCombat();
    const auto [phase, refusal] = NextRest(m_players, rest, aNow - std::min(m_since, aNow), m_interrupted);
    if (!refusal.empty())
        m_world.refuse(rest.starter, refusal);
    if (phase == RestPhase::Running && rest.phase == RestPhase::Opening)
        m_nextStep = aNow + 1000;
    if (m_opened && phase == rest.phase && before == rest.remaining)
        return;
    rest.calendar = aCalendar;
    if (m_opened || phase != RestPhase::Finished)
    {
        rest.phase = phase;
        m_out.Broadcast(MessageFrom<NotifyWaitState>(rest));
    }
    else
    {
        rest.phase = RestPhase::Refused;
        m_out.SendTo(rest.starter, MessageFrom<NotifyWaitState>(rest));
    }
    m_opened = true;
    m_since = aNow;
    if (phase == RestPhase::Finished)
    {
        m_rest.reset();
        m_anchor.reset();
    }
}

void HostTime::CastWeather(GameLoop, PlayerId aSender, const WeatherSpell& aSpell, const ActorFacts& aCaster)
{
    if (m_players.contains(aSender) && AcceptWeatherSpell(aSender, m_host, aSpell, aCaster))
        m_weather.push_back(aSpell);
}

void HostTime::Weather(TimePort& aPort, const SkyView& aSky)
{
    if (!StaticWeatherForm(aSky.shown))
        return;
    for (auto& [player, clock] : m_players)
    {
        if (!clock.region || player == m_host)
            continue;
        const auto region = *clock.region;
        const auto weather = UseRegionWeather(aSky, region)
                                 ? RegionalSky(aPort.RegionWeather(region, aSky.shown), aSky.shown)
                                 : aSky.shown;
        if (clock.sentWeather == weather)
            continue;
        m_out.SendTo(player, MessageFrom<NotifyWeatherChange>({region, weather}));
        clock.sentWeather = weather;
    }
}

void HostTime::BetweenFrames(GameLoop, TimePort& aPort, uint64_t aNow)
{
    for (const auto& spell : std::exchange(m_weather, {}))
        aPort.ChangeWeather(spell);
    // A movie may have stepped even on an interrupt. Only the movie-free host needs a step here.
    auto counter = m_rest && m_rest->phase == RestPhase::Running ? aPort.Remaining() : std::nullopt;
    if (counter && DriveRest(*counter, aNow, m_nextStep, m_interrupted))
        counter->remaining = aPort.StepRest();
    // 40485 also advances the calendar. Publish both values from the same completed step.
    auto local = aPort.ReadTime();
    const auto waited =
        m_rest && counter && counter->remaining < m_rest->remaining ? m_rest->remaining - counter->remaining : 0;
    m_playedSeconds += static_cast<double>(ActorSeconds(m_processSeconds, local, waited));
    m_processSeconds = local.processSeconds;
    // A sheet accepted this frame already includes the time before receipt.
    for (auto& [_, member] : m_players)
        if (!member.sheetAt)
            member.sheetAt = m_playedSeconds;
    Weather(aPort, local.sky);
    if (!local.calendar || !ValidClock(*local.calendar))
        return;
    if (m_rest)
        return Countdown(*m_rest, counter, *local.calendar, aNow);
    if ((!m_trips.empty() || m_minutes) && local.calendar->TimeScale > 0)
    {
        for (const float hours : m_trips)
        {
            // Skyrim fires a day change at most once per advance.
            const auto days = static_cast<unsigned>(hours / 24.f);
            for (unsigned i = 0; i < days; ++i)
                aPort.Advance(24.f);
            if (const auto remainder = hours - static_cast<float>(days) * 24.f; remainder > 0)
                aPort.Advance(remainder);
        }
        m_trips.clear();
        if (m_minutes)
        {
            if (const auto current = aPort.ReadTime().calendar)
                if (const float gap = HoursUntil(current->Time, *m_minutes); gap > 0)
                    aPort.Advance(gap);
            m_minutes.reset();
        }
        m_anchor.reset();
        local = aPort.ReadTime();
    }
    const float rate = SlowestOther(m_players, {});
    if (local.calendar && SendClock(m_anchor, *local.calendar, aNow, rate))
    {
        m_anchor = ClockAnchor{*local.calendar, aNow, rate};
        m_out.Broadcast(MessageFrom<NotifyTimeSettings>({*local.calendar}), m_host);
    }
}
} // namespace Coop
