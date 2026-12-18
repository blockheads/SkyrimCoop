#include <BSTimer.h>
#include <Forms/TESWeather.h>
#include <Functions/Core.h>
#include <Functions/World.h>
#include <PlayerCharacter.h>
#include <RTTI.h>
#include <Sky/Sky.h>
#include <TES.h>
#include <TimeManager.h>
#include <VersionDb.h>
#include <adapters/Time/Time.h>
#include <adapters/Time/TravelClock.h>

namespace Coop::Native
{
namespace
{
thread_local TravelClock* s_travel{};

bool Complete(const TimeData* apTime)
{
    return apTime && apTime->GameYear && apTime->GameMonth && apTime->GameDay && apTime->GameHour &&
           apTime->GameDaysPassed && apTime->TimeScale;
}

uint32_t Id(const TESForm* apForm)
{
    return apForm ? apForm->formID : 0;
}
} // namespace

TravelClock::TravelClock() : m_scope(s_travel, this)
{
}

void TravelClock::Skipped(float aHours)
{
    if (s_travel)
        s_travel->m_hours += aHours;
}

void Time::Enable(bool aGuest)
{
    if (!m_enabled)
    {
        m_wanted = Own(BSTimer::RequestedRate());
        m_guest = aGuest;
        m_enabled = true;
    }
    Menus(true);
}

void Time::Detach()
{
    m_enabled = false;
    m_guest = false;
    m_wait = Wait::Idle;
    m_set = 0;
    m_held = 0;
}

void Time::Release(bool aReplaced)
{
    m_enabled = false;
    if (!aReplaced)
    {
        EndRest();
        if (auto* sky = Sky::Get(); sky && m_held && Id(sky->pOverrideWeather) == m_held)
            sky->ReleaseWeatherOverride();
    }
    m_withoutMenu = false;
    LimitRate(1.f);
    if (!aReplaced)
        m_warned = false; // once per session, not per world
    Menus(false);
    PlayerModel(false);
    Detach();
}

LocalTime Time::ReadTime()
{
    LocalTime result;
    if (auto* lists = m_guest ? nullptr : ProcessLists::Get())
    {
        ENGINE_FUNCTION(readClock, 41337);
        result.processSeconds = readClock(lists);
    }
    if (const auto* time = TimeData::Get(); Complete(time))
        result.calendar = TimeModel{time->TimeScale->f,
                                    time->GameHour->f,
                                    static_cast<uint32_t>(time->GameYear->f),
                                    static_cast<uint32_t>(time->GameMonth->f),
                                    static_cast<uint32_t>(time->GameDay->f),
                                    static_cast<uint32_t>(time->rawDaysPassed)};
    if (auto* sky = Sky::Get())
    {
        const auto region = Id(Sky::PlayerWeatherRegion());
        result.sky = {region, Id(sky->GetWeather()), Id(sky->pOverrideWeather), m_set.load()};
    }
    result.rate = m_wanted;
    if (auto* player = PlayerCharacter::Get())
        result.combat = player->IsInCombat();
    return result;
}

bool Time::Skip(const TimeData& aTime, float aSeconds) const
{
    if (!m_guest)
        return false;
    if (aTime.TimeScale)
        TravelClock::Skipped(aSeconds * aTime.TimeScale->f / 3600.f);
    return true;
}

void Time::Advance(float aHours)
{
    auto* time = TimeData::Get();
    if (Complete(time) && time->TimeScale->f > 0.f)
        m_calls.advance(time, aHours * 3600.f / time->TimeScale->f);
}

void Time::SetClock(const TimeModel& aTime)
{
    auto* time = TimeData::Get();
    if (!Complete(time))
        return;
    time->TimeScale->f = aTime.TimeScale;
    time->GameYear->f = static_cast<float>(aTime.Year);
    time->GameMonth->f = static_cast<float>(aTime.Month);
    time->GameDay->f = static_cast<float>(aTime.Day);
    time->GameHour->f = aTime.Time;
    time->rawDaysPassed = static_cast<float>(aTime.DaysPassed);
    time->GameDaysPassed->f = time->rawDaysPassed + aTime.Time / 24.f;
}

float Time::Own(float aRequested)
{
    const float own = m_calls.own(aRequested);
    if (own != aRequested && !m_warned.exchange(true))
        spdlog::warn("Skyrim's clock rate reads {}, which is no rate to share. Counted as {} (sgtm, or a wrong address).",
                     aRequested, own);
    return own;
}

float Time::Requested(float aRate, bool aPlaying)
{
    if (aPlaying)
        static_cast<void>(Own(aRate));
    const auto answer = m_calls.answer(aRate, aPlaying, m_limit);
    m_wanted = answer.noted;
    return answer.applied;
}

void Time::LimitRate(float aOtherPlayers)
{
    if (m_limit.exchange(aOtherPlayers) != aOtherPlayers)
        if (auto* timer = BSTimer::Get())
            m_calls.rate(timer, m_calls.limit(m_wanted, aOtherPlayers), false);
}

uint32_t Time::RegionWeather(uint32_t aRegion, uint32_t aShown)
{
    auto* region = Cast<TESRegion>(TESForm::GetById(aRegion));
    if (!region)
        return 0;
    if (!region->pCurrentWeather)
        if (auto* shown = Cast<TESWeather>(TESForm::GetById(aShown)))
            region->SetCurrentWeather(shown);
    return Id(region->pCurrentWeather);
}

void Time::Weather(const TESWeather* apWeather, bool aOverride)
{
    if (!aOverride)
        m_set = Id(apWeather);
}

void Time::Updating(Sky& aSky)
{
    if (m_set && Sky::PlayerWeatherRegion())
        m_set = 0;
    // Do this inside 26231. Even a small backward correction otherwise ages the override by a day.
    if (m_held && Id(aSky.pOverrideWeather) == m_held && !aSky.pLastWeather)
        aSky.lastWeatherUpdate = aSky.currentGameHour;
}

void Time::ChangeWeather(const WeatherSpell& aSpell)
{
    auto* sky = Sky::Get();
    if (!sky)
        return;
    if (aSpell.action == WeatherAction::Release)
    {
        sky->ReleaseWeatherOverride();
        return;
    }
    auto* weather = Cast<TESWeather>(TESForm::GetById(aSpell.weather));
    if (!weather)
        return;
    if (aSpell.action == WeatherAction::Force)
    {
        ENGINE_FUNCTION(force, 26243);
        force(sky, weather, aSpell.overrideWeather);
    }
    else
    {
        ENGINE_FUNCTION(set, 26241);
        set(sky, weather, aSpell.overrideWeather, aSpell.accelerate);
    }
}

void Time::HoldWeather(uint32_t aWeather)
{
    auto* sky = Sky::Get();
    if (!sky || Id(sky->GetWeather()) == Sky::kWorldMapWeather)
        return;
    if (Id(sky->pOverrideWeather) != aWeather)
    {
        auto* weather = Cast<TESWeather>(TESForm::GetById(aWeather));
        if (!weather)
            return;
        m_calls.weather(sky, weather, true, false);
        m_held = aWeather;
    }
}
} // namespace Coop::Native
