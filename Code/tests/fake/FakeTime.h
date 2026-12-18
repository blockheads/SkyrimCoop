#pragma once
#include <catch2/catch.hpp>
#include <time/TimePort.h>
#include <time/rules/Clock.h>
#include <vector>

namespace Coop::Tests
{
struct FakeTime final : TimePort
{
    LocalTime local{TimeModel{20, 22.5f, 201, 11, 31, 83}, {11, 101}};
    std::map<uint32_t, uint32_t> regions;
    std::vector<float> followedHours;
    std::vector<uint32_t> fades;
    float limit{1};
    float requested{1};             // Skyrim's requested rate (388443): its own request or our last write
    float rate{1};                  // what its clock runs at
    std::optional<float> loadAsks; // what Skyrim asks for in a load, after input closed and before the release
    uint32_t held{}, remaining{}, elapsed{};
    bool enabled{}, open{}, ready{true}, driver{}, sleeping{}, guest{}, hideQueued{}, manual{};
    int starts{}, stops{}, interrupted{}, advances{}, releases{};
    std::map<ItemWindow, MenuTarget> targets;

    void Enable(bool aGuest) override
    {
        if (!enabled)
            local.rate = OwnRate(requested);
        enabled = true;
        guest = aGuest;
    }
    void Release(bool aReplaced) override
    {
        ++releases;
        if (aReplaced && loadAsks)
            Ask(*loadAsks, false);
        enabled = guest = false;
        EndRest();
        if (local.sky.overrideWeather == held)
            local.sky.overrideWeather = 0;
        held = 0;
        LimitRate(1);
    }
    // Skyrim asks for a rate (68245): a kill cam, Slow Time, the player's death.
    void Ask(float aRate, bool aPlaying = true)
    {
        const auto answer = AnswerRate(aRate, aPlaying, limit);
        local.rate = answer.noted;
        Run(answer.applied);
    }
    void Run(float aRate)
    {
        requested = rate = aRate;
    }
    LocalTime ReadTime() override
    {
        return local;
    }
    void SetClock(const TimeModel& aTime) override
    {
        REQUIRE(guest);
        local.calendar = aTime;
    }
    void Advance(float aHours) override
    {
        REQUIRE_FALSE(guest);
        ++advances;
        auto& clock = *local.calendar;
        clock.Time += aHours;
        if (clock.Time > 24)
        {
            clock.Time -= 24;
            ++clock.DaysPassed;
            if (++clock.Day > 31)
            {
                clock.Day = 1;
                if (++clock.Month > 11)
                {
                    ++clock.Year;
                    clock.Month = 0;
                }
            }
        }
    }
    void LimitRate(float aRate) override
    {
        if (limit == aRate)
            return;
        limit = aRate;
        Run(ClockRate(local.rate, limit));
    }
    uint32_t RegionWeather(uint32_t aRegion, uint32_t aShown) override
    {
        return regions.contains(aRegion) ? regions.at(aRegion) : aShown;
    }
    void HoldWeather(uint32_t aWeather) override
    {
        REQUIRE(guest);
        fades.push_back(aWeather);
        held = local.sky.shown = local.sky.overrideWeather = aWeather;
    }
    std::vector<WeatherSpell> weather;
    void ChangeWeather(const WeatherSpell& aSpell) override
    {
        REQUIRE_FALSE(guest);
        weather.push_back(aSpell);
        if (aSpell.action == WeatherAction::Release)
            local.sky.overrideWeather = 0;
        else if (aSpell.overrideWeather)
            local.sky.shown = local.sky.overrideWeather = aSpell.weather;
        else
            local.sky = {0, aSpell.weather, 0, aSpell.weather};
    }
    void OpenRest(bool aSleep) override
    {
        open = true;
        sleeping = aSleep;
    }
    bool RestReady() override
    {
        return open && ready;
    }
    bool BeginRest(RestChoice aChoice, bool aDrive) override
    {
        REQUIRE(open);
        REQUIRE(sleeping == aChoice.sleep);
        REQUIRE(guest != aDrive);
        manual = aDrive && (!ready || hideQueued);
        ++starts;
        driver = aDrive;
        remaining = aChoice.hours * 3600;
        return true;
    }
    std::optional<RestCounter> Remaining() override
    {
        if (driver)
            return RestCounter{remaining, manual};
        return {};
    }
    uint32_t StepRest() override
    {
        REQUIRE(manual);
        Step(900);
        return remaining;
    }
    void Step(uint32_t aSeconds)
    {
        REQUIRE(driver);
        REQUIRE(aSeconds <= remaining);
        remaining -= aSeconds;
        elapsed += aSeconds;
        Advance(static_cast<float>(aSeconds) / 3600);
    }
    void Follow(uint32_t aRemaining) override
    {
        REQUIRE_FALSE(driver);
        REQUIRE(aRemaining < remaining);
        followedHours.push_back(local.calendar->Time);
        elapsed += remaining - aRemaining;
        remaining = aRemaining;
    }
    void EndRest() override
    {
        if (open)
        {
            ++stops;
            if (remaining)
                ++interrupted;
        }
        driver = open = false;
        remaining = 0;
    }
    std::optional<MenuTarget> Target(ItemWindow aWindow) override
    {
        if (targets.contains(aWindow))
            return targets.at(aWindow);
        return {};
    }
    void Close(ItemWindow aWindow) override
    {
        targets.erase(aWindow);
    }
};
} // namespace Coop::Tests
