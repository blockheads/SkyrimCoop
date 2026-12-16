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
    const auto step = ChangeClockParty(true, m_rest);
    m_interrupted = step.interrupt;
    Rates();
    if (step.sample)
        m_anchor.reset();
}

void HostTime::Leave(GameLoop, PlayerId aPlayer)
{
    if (!m_players.erase(aPlayer))
        return;
    m_interrupted = ChangeClockParty(false, m_rest).interrupt;
    Rates();
}

void HostTime::RecordedSheet(GameLoop, PlayerId aPlayer)
{
    if (auto* member = Find(m_players, aPlayer))
        member->sheetAt.reset();
}

float HostTime::PlayedSinceSheet(PlayerId aPlayer) const
{
    return SinceSheet(aPlayer, m_host, Find(m_players, aPlayer), m_playedSeconds);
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

void HostTime::ReportClock(GameLoop, PlayerId aSender, ActorLife aBody, float aRate, bool aCombat)
{
    auto* member = Find(m_players, aSender);
    if (!member || !ValidRate(aRate))
        return;
    member->localCombat = aCombat ? aBody : ActorLife{};
    member->rate = aRate;
    Rates();
}

void HostTime::ReportRegion(GameLoop, PlayerId aSender, uint32_t aRegion)
{
    auto* member = Find(m_players, aSender);
    if (!member || member->region == aRegion || (aRegion && !StaticWeatherForm(aRegion)))
        return;
    member->region = aRegion;
    member->sentWeather = 0;
}

std::string HostTime::Command(GameLoop, PlayerId aSender, uint32_t aMinutes, uint32_t aWeather)
{
    if (!m_players.contains(aSender))
        return {};
    auto command = DescribeTimeCommand(aMinutes, aWeather);
    if (command.empty())
        return {};
    if (aWeather)
        m_weather.push_back({{}, aWeather, WeatherAction::Force});
    else
        m_minutes = aMinutes;
    return command;
}

void HostTime::Travel(GameLoop, PlayerId aLeader, uint64_t aTrip, float aHours)
{
    auto* member = Find(m_players, aLeader);
    if (!member || !AdvanceTrip(m_host, aLeader, member->trip, aTrip, aHours))
        return;
    member->trip = aTrip;
    member->sheetAt = TravelSheet(member->sheetAt, m_anchor, aHours);
    m_trips.push_back(aHours);
}

RestRefusal HostTime::RequestRest(GameLoop, PlayerId aSender, const RestInput& aRequest,
                                  std::span<const RestActor> aActors)
{
    const auto reply = DecideRest(m_players, m_rest ? &*m_rest : nullptr, aSender, aRequest, aActors);
    switch (reply.action)
    {
    case RestDecision::Ignore:
        break;
    case RestDecision::Refuse:
        m_players.at(aSender).choice = aRequest.id;
        m_out.SendTo(aSender, MessageFrom<NotifyWaitState>({{}, aSender, aRequest.id, 0, false, RestPhase::Refused}));
        return {aSender, reply.refusal};
    case RestDecision::Open:
        m_players.at(aSender).choice = aRequest.id;
        for (auto& [_, player] : m_players)
            player.ready = false;
        m_rest =
            RestState{m_out.NewAction(),    aSender, aRequest.id, aRequest.hours, aRequest.sleep, RestPhase::Opening,
                      aRequest.hours * 3600};
        m_opened = m_interrupted = false;
        break;
    case RestDecision::Ready:
        m_players.at(aSender).ready = true;
        break;
    case RestDecision::Interrupt:
        m_interrupted = true;
        break;
    }
    return {};
}

RestRefusal HostTime::Countdown(RestState& rest, std::optional<RestCounter> aCounter, const TimeModel& aCalendar,
                                uint64_t aNow, std::span<const RestActor> aActors)
{
    const auto tick = CountdownRest(m_players, rest, m_opened, m_interrupted, m_since, m_nextStep, aNow,
                                    aCounter, aCalendar, aActors);
    m_since = tick.since;
    m_nextStep = tick.next;
    if (tick.delivery == RestDelivery::Quiet)
        return {};
    rest = tick.state;
    if (tick.delivery == RestDelivery::Broadcast)
        m_out.Broadcast(MessageFrom<NotifyWaitState>(rest));
    else
        m_out.SendTo(rest.starter, MessageFrom<NotifyWaitState>(rest));
    m_opened = true;
    if (tick.finished)
    {
        m_rest.reset();
        m_anchor.reset();
        return {tick.state.starter, tick.refusal};
    }
    return {};
}

void HostTime::CastWeather(GameLoop, PlayerId aSender, const WeatherSpell& aSpell, const ActorFacts& aCaster)
{
    if (m_players.contains(aSender) && AcceptWeatherSpell(aSender, m_host, aSpell, aCaster))
        m_weather.push_back(aSpell);
}

void HostTime::Weather(TimePort& aPort, const SkyView& aSky)
{
    for (auto& [player, clock] : m_players)
    {
        const auto step = WeatherFor(aSky, player, m_host, clock.region);
        if (!step)
            continue;
        std::optional<uint32_t> regional;
        if (step->regional)
            regional = aPort.RegionWeather(step->region, aSky.shown);
        if (const auto weather = WeatherChange(clock.sentWeather, aSky.shown, regional))
        {
            m_out.SendTo(player, MessageFrom<NotifyWeatherChange>({step->region, *weather}));
            clock.sentWeather = *weather;
        }
    }
}

RestRefusal HostTime::BetweenFrames(GameLoop, TimePort& aPort, uint64_t aNow, std::span<const RestActor> aActors)
{
    for (const auto& spell : std::exchange(m_weather, {}))
        aPort.ChangeWeather(spell);
    // A movie may have stepped even on an interrupt. Only the movie-free host needs a step here.
    auto counter = m_rest && m_rest->phase == RestPhase::Running ? aPort.Remaining() : std::nullopt;
    if (counter && DriveRest(*counter, aNow, m_nextStep, m_interrupted))
        counter->remaining = aPort.StepRest();
    // 40485 also advances the calendar. Publish both values from the same completed step.
    auto local = aPort.ReadTime();
    const auto waited = ElapsedRest(m_rest, counter);
    m_playedSeconds += static_cast<double>(ActorSeconds(m_processSeconds, local, waited));
    m_processSeconds = local.processSeconds;
    // A sheet accepted this frame already includes the time before receipt.
    for (auto& [_, member] : m_players)
        if (!member.sheetAt)
            member.sheetAt = m_playedSeconds;
    Weather(aPort, local.sky);
    const auto plan = HostCalendar(local.calendar, m_rest, m_trips, m_minutes);
    if (plan.step == CalendarStep::Wait)
        return {};
    if (plan.step == CalendarStep::Rest && m_rest && local.calendar)
        return Countdown(*m_rest, counter, *local.calendar, aNow, aActors);
    if (plan.step == CalendarStep::Advance)
    {
        for (const auto hours : plan.advances)
            aPort.Advance(hours);
        m_trips.clear();
        if (plan.minutes)
        {
            if (const auto gap = AdvanceTo(aPort.ReadTime().calendar, *plan.minutes))
                aPort.Advance(*gap);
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
    return {};
}
} // namespace Coop
