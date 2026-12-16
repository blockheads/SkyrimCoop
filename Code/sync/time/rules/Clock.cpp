#include <algorithm>
#include <cmath>
#include <format>
#include <time/rules/Clock.h>

namespace Coop
{
float SkippedSeconds(float aGameSeconds, float aTimeScale)
{
    if (aTimeScale <= 0 || aGameSeconds <= 0)
        return 0;
    const float seconds = aGameSeconds / aTimeScale;
    return std::isfinite(seconds) ? seconds : 0.f;
}

float ActorSeconds(std::optional<float> aPrevious, const LocalTime& aNow, uint32_t aRestSeconds)
{
    const auto current = aNow.processSeconds;
    if (!aPrevious || !current || !std::isfinite(*aPrevious) || !std::isfinite(*current) || *aPrevious < 0 ||
        *current < 0)
        return 0;
    if (*current >= *aPrevious)
        return *current - *aPrevious;
    // 41338 resets above 100000. WaitStep (40485) still advances the actor by the whole step.
    return aNow.calendar ? SkippedSeconds(static_cast<float>(aRestSeconds), aNow.calendar->TimeScale) : 0.f;
}

bool ValidClock(const TimeModel& aTime)
{
    return aTime.Month < 12 && aTime.Day >= 1 && aTime.Day <= 31 && aTime.Time >= 0 && aTime.Time <= 24 &&
           std::isfinite(aTime.TimeScale) && aTime.TimeScale >= 0;
}

bool ValidRate(float aRate)
{
    return aRate > 0 && aRate <= 1;
}

float SlowestOther(const ClockParty& aPlayers, PlayerId aPlayer)
{
    float rate = 1;
    for (const auto& [player, clock] : aPlayers)
        if (player != aPlayer)
            rate = std::min(rate, clock.rate);
    return rate;
}

float ClockRate(float aLocal, float aOthers)
{
    return aOthers < 1.f ? std::min(aLocal, aOthers) : aLocal;
}

TimeModel ProjectClock(const ClockAnchor& aAnchor, uint64_t aNow, float aRate)
{
    // Skyrim owns midnight (including the date, month length, and whole days passed).
    // Continue a reliable anchor until the host changes it or the projected hour reaches midnight.
    auto time = aAnchor.calendar;
    if (aNow > aAnchor.at)
    {
        const auto ms = aNow - aAnchor.at;
        time.Time = std::min(24.f, time.Time + static_cast<float>(ms) * aRate * time.TimeScale / 3600000.f);
    }
    return time;
}

bool SendClock(const std::optional<ClockAnchor>& aLast, const TimeModel& aCurrent, uint64_t aNow, float aRate)
{
    if (!aLast || aNow < aLast->at || aLast->rate != aRate)
        return true;
    auto predicted = ProjectClock(*aLast, aNow, aRate);
    if (std::abs(predicted.Time - aCurrent.Time) > 1.f / 60)
        return true;
    predicted.Time = aCurrent.Time;
    return predicted != aCurrent;
}

float HoursUntil(float aHour, uint32_t aMinutes)
{
    if (aMinutes >= 24 * 60)
        return 0;
    const float gap = static_cast<float>(aMinutes) / 60.f - aHour;
    return gap < 0 ? gap + 24.f : gap;
}

bool AdvanceTrip(PlayerId aHost, PlayerId aLeader, uint64_t aPrevious, uint64_t aTrip, float aHours)
{
    // 36291 counts one DaysPassed event per call. Longer trips must be applied one day at a time.
    return aHost != aLeader && aTrip > aPrevious && aHours > 0 && aHours <= 24.f * 31;
}

bool AcceptWeatherSpell(PlayerId aSender, PlayerId aHost, const WeatherSpell& aSpell, const ActorFacts& aCaster)
{
    if (aSender == aHost || !aCaster.player || !aCaster.alive || aCaster.owner != aSender ||
        aCaster.body != aSpell.caster || aSpell.caster.actor == SubjectId{} || aSpell.caster.life == LifeId{})
        return false;
    switch (aSpell.action)
    {
    case WeatherAction::Set:
        return StaticWeatherForm(aSpell.weather);
    case WeatherAction::Force:
        return StaticWeatherForm(aSpell.weather) && !aSpell.accelerate;
    case WeatherAction::Release:
        return !aSpell.weather && !aSpell.overrideWeather && !aSpell.accelerate;
    }
    return false;
}

std::string DescribeTimeCommand(uint32_t aMinutes, uint32_t aWeather)
{
    // Zero minutes with no weather means midnight. An unknown preset must never fall back to it.
    if (!aWeather && aMinutes < 1440)
        return std::format("/settime {} {}", aMinutes / 60, aMinutes % 60);
    if (aMinutes)
        return {};
    for (const auto& preset : kWeatherPresets)
        if (preset.form == aWeather)
            return std::format("/weather {}", preset.name);
    return {};
}

bool StaticWeatherForm(uint32_t aForm)
{
    return aForm && aForm < 0xff000000 && aForm != 0xa6858; // the world map's private weather
}

uint32_t RegionalSky(uint32_t aRegional, uint32_t aShown)
{
    return StaticWeatherForm(aRegional) ? aRegional : aShown;
}

bool FadeWeather(const SkyView& aSky, uint32_t aWanted)
{
    return StaticWeatherForm(aWanted) && aSky.shown != 0xa6858 && aSky.overrideWeather != aWanted;
}

bool UseRegionWeather(const SkyView& aSky, uint32_t aRegion)
{
    const bool forced = aSky.overrideWeather == aSky.shown || (!aSky.region && aSky.set == aSky.shown);
    return !forced && aRegion && aRegion != aSky.region;
}

CalendarSkip CalendarSkip::Decide(bool aGuest, bool aTravel, float aSeconds, std::optional<float> aScale)
{
    CalendarSkip step{aGuest};
    if (aGuest && aTravel && aScale)
        step.travelHours = aSeconds * *aScale / 3600.f;
    return step;
}

std::optional<uint32_t> SkyView::SeedRegion(bool aHasWeather, uint32_t aShown)
{
    if (aHasWeather)
        return {};
    return aShown;
}

ClockMembership ChangeClockParty(bool aJoin, const std::optional<RestState>& aRest)
{
    return {aRest.has_value(), aJoin};
}

float SinceSheet(PlayerId aPlayer, PlayerId aHost, const ClockMember* apMember, double aPlayed)
{
    if (aPlayer == aHost || !apMember || !apMember->sheetAt)
        return 0;
    return static_cast<float>(aPlayed - *apMember->sheetAt);
}

std::optional<double> TravelSheet(std::optional<double> aSheet, const std::optional<ClockAnchor>& aAnchor, float aHours)
{
    // 40445 ages the leader's effects. The party follows by MoveTo.
    if (aSheet && aAnchor)
        *aSheet -= static_cast<double>(SkippedSeconds(aHours * 3600.f, aAnchor->calendar.TimeScale));
    return aSheet;
}

std::optional<WeatherDelivery> WeatherFor(const SkyView& aSky, PlayerId aPlayer, PlayerId aHost,
                                          std::optional<uint32_t> aRegion)
{
    if (!StaticWeatherForm(aSky.shown) || !aRegion || aPlayer == aHost)
        return {};
    return WeatherDelivery{*aRegion, UseRegionWeather(aSky, *aRegion)};
}

std::optional<uint32_t> WeatherChange(uint32_t aSent, uint32_t aShown, std::optional<uint32_t> aRegional)
{
    const auto weather = aRegional ? RegionalSky(*aRegional, aShown) : aShown;
    if (aSent == weather)
        return {};
    return weather;
}

CalendarPlan HostCalendar(const std::optional<TimeModel>& aClock, const std::optional<RestState>& aRest,
                           std::span<const float> aTrips, std::optional<uint32_t> aMinutes)
{
    if (!aClock || !ValidClock(*aClock))
        return {};
    if (aRest)
        return {CalendarStep::Rest};
    if ((aTrips.empty() && !aMinutes) || aClock->TimeScale <= 0)
        return {CalendarStep::Publish};
    CalendarPlan plan{CalendarStep::Advance, {}, aMinutes};
    for (const float hours : aTrips)
    {
        // Skyrim fires a day change at most once per advance.
        const auto days = static_cast<unsigned>(hours / 24.f);
        plan.advances.insert(plan.advances.end(), days, 24.f);
        if (const auto remainder = hours - static_cast<float>(days) * 24.f; remainder > 0)
            plan.advances.push_back(remainder);
    }
    return plan;
}

std::optional<float> AdvanceTo(const std::optional<TimeModel>& aCurrent, uint32_t aMinutes)
{
    if (aCurrent)
        if (const float gap = HoursUntil(aCurrent->Time, aMinutes); gap > 0)
            return gap;
    return {};
}

bool RequestWeather(bool aGuest, bool aPlaying)
{
    return aGuest && aPlaying;
}

bool ReceiveCalendar(bool aGuest, const TimeModel& aTime)
{
    return aGuest && ValidClock(aTime);
}

bool ReceiveWeather(bool aGuest, std::optional<uint32_t> aCurrent, uint32_t aRegion, uint32_t aWeather)
{
    return aGuest && aCurrent == aRegion && StaticWeatherForm(aWeather);
}

ClockChanges ObserveClock(const LocalTime& aLocal, float aReported, bool aCombat, bool aGuest,
                          std::optional<uint32_t> aRegion)
{
    const float rate = ValidRate(aLocal.rate) ? aLocal.rate : 1.f;
    return {rate, aReported != rate || aCombat != aLocal.combat, aGuest && aRegion != aLocal.sky.region};
}

GuestClock UpdateGuestClock(bool aGuest, const LocalTime& aLocal, const std::optional<RestState>& aRest,
                            const std::optional<ClockAnchor>& aAnchor, bool aReports, uint64_t aNow,
                            float aReported, float aLimit, uint32_t aWeather)
{
    GuestClock step;
    if (!aGuest)
        return step;
    if (aRest && !aReports && aLocal.calendar != aRest->calendar)
        step.restore = aRest->calendar;
    if (aAnchor && !aRest)
    {
        step.project = ProjectClock(*aAnchor, aNow, aAnchor->rate);
        const auto rate = ClockRate(aReported, aLimit);
        if (rate != aAnchor->rate)
            step.rebase = ClockAnchor{*step.project, aNow, rate};
    }
    step.fade = FadeWeather(aLocal.sky, aWeather);
    return step;
}
} // namespace Coop
