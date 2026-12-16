#pragma once
#include <Wire/Message.h>
#include <Values/Rest.h>
#include <Values/TimeModel.h>
#include <Values/Weather.h>

namespace Payloads
{
using Coop::RestInput;
using Coop::RestState;
using Coop::WeatherSpell;

struct LocalClock
{
    float rate{1.f};
    bool combat{};
    template <class T> void Fields(T& a) noexcept
    {
        a(rate, combat);
    }
    bool operator==(const LocalClock&) const = default;
};

// The slowest clock the other players' games want: the receiving game runs no faster.
struct TimeScale
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Multiplier); }
    bool operator==(const TimeScale&) const noexcept = default;

    float Multiplier{1.f};
};

struct TimeSettings
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(timeModel); }
    bool operator==(const TimeSettings&) const noexcept = default;

    TimeModel timeModel;
};

struct SetTimeCommand
{
    uint32_t minutes{};
    uint32_t weather{};
    template <class T> void Fields(T& a) noexcept
    {
        a(minutes, weather);
    }
    bool operator==(const SetTimeCommand&) const = default;
};

// Static forms use the matched installation's load order, including light plugins.
struct WeatherRegion
{
    uint32_t region{};
    template <class T> void Fields(T& a) noexcept
    {
        a(region);
    }
    bool operator==(const WeatherRegion&) const = default;
};

struct WeatherChange
{
    uint32_t region{};
    uint32_t weather{};
    template <class T> void Fields(T& a) noexcept
    {
        a(region, weather);
    }
    bool operator==(const WeatherChange&) const = default;
};
} // namespace Payloads

struct NotifyTimeScale final : MessageOf<Payloads::TimeScale, kNotifyTimeScale> {};
// How fast a player's game wants its clock to run (1 normal; a kill cam, Slow Time or a bow zoom slow it).
struct TimeScaleRequest final : MessageOf<Payloads::LocalClock, kTimeScaleRequest> {};
struct NotifyTimeSettings final : MessageOf<Payloads::TimeSettings, kNotifyTimeSettings> {};
struct SetTimeCommandRequest final : MessageOf<Payloads::SetTimeCommand, kSetTimeCommandRequest> {};
struct RequestSpellWeather final : MessageOf<Payloads::WeatherSpell, kRequestSpellWeather> {};
struct NotifyWeatherChange final : MessageOf<Payloads::WeatherChange, kNotifyWeatherChange> {};
struct WeatherRegionRequest final : MessageOf<Payloads::WeatherRegion, kWeatherRegionRequest> {};
struct WaitRequest final : MessageOf<Payloads::RestInput, kWaitRequest> {};
struct NotifyWaitState final : MessageOf<Payloads::RestState, kNotifyWaitState> {};
