#include <Functions/Core.h>
#include <Functions/Interface.h>
#include <Functions/World.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Intercepts/Time.h>

namespace Hooks
{
namespace
{
TimeCallbacks s_callbacks{};

struct Calendar : Detour<36291>
{
    static constexpr bool kRecorded = false;
    static void Hook(TimeData* apTime, float aSeconds)
    {
        if (!s_callbacks.skip || !s_callbacks.skip(*apTime, aSeconds))
            Real(apTime, aSeconds);
    }
    static void Plain(TimeData* apTime, float aSeconds)
    {
        Real(apTime, aSeconds);
    }
};

struct Rate : Detour<68245>
{
    static void Hook(BSTimer* apTimer, float aRate, bool aForce)
    {
        Real(apTimer, s_callbacks.rate ? s_callbacks.rate(aRate) : aRate, aForce);
    }
    static void Plain(BSTimer* apTimer, float aRate, bool aForce)
    {
        Real(apTimer, aRate, aForce);
    }
};

struct Weather : Detour<26241>
{
    static void Hook(Sky* apSky, TESWeather* apWeather, bool aOverride, bool aAccelerate)
    {
        if (s_callbacks.weather)
            s_callbacks.weather(apWeather, aOverride);
        Real(apSky, apWeather, aOverride, aAccelerate);
    }
    static void Plain(Sky* apSky, TESWeather* apWeather, bool aOverride, bool aAccelerate)
    {
        Real(apSky, apWeather, aOverride, aAccelerate);
    }
};

struct Force : Detour<26243>
{
    static void Hook(Sky* apSky, TESWeather* apWeather, bool aOverride)
    {
        if (s_callbacks.weather)
            s_callbacks.weather(apWeather, aOverride);
        Real(apSky, apWeather, aOverride);
    }
};

struct SkyUpdate : Detour<26231>
{
    static constexpr bool kRecorded = false;
    static void Hook(Sky* apSky)
    {
        if (s_callbacks.updating)
            s_callbacks.updating(*apSky);
        Real(apSky);
    }
};

// Preserve the existing runtime choice of SleepWaitMenu::OK.
#if COOP_SKYRIM_1_6_1170
struct Confirm : Detour<52488>
#else
struct Confirm : Detour<524025>
#endif
{
    static void Hook(const FxDelegateArgs& aArgs)
    {
        if (!s_callbacks.choose || !s_callbacks.choose(aArgs))
            Real(aArgs);
    }
    static void Plain(const FxDelegateArgs& aArgs)
    {
        Real(aArgs);
    }
};

struct Cancel : Detour<52489>
{
    static void Hook(const FxDelegateArgs& aArgs)
    {
        if (!s_callbacks.cancel || !s_callbacks.cancel())
            Real(aArgs);
    }
};

struct RestMenu : Detour<52486>
{
    static UI_MESSAGE_RESULTS Hook(SleepWaitMenu* apMenu, UIMessage& aMessage)
    {
        if (s_callbacks.consume && s_callbacks.consume(*apMenu, aMessage))
            return UI_MESSAGE_RESULTS::kHandled;
        return Real(apMenu, aMessage);
    }
};

Initializer s_time([] {
    Install<Calendar>();
    Install<Rate>();
    Install<Weather>();
    Install<Force>();
    Install<SkyUpdate>();
    Install<Confirm>();
    Install<Cancel>();
    Install<RestMenu>();
});
} // namespace

void SetTimeCallbacks(TimeCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}
void AdvanceCalendar(TimeData* apTime, float aSeconds)
{
    Calendar::Plain(apTime, aSeconds);
}
void SetRate(BSTimer* apTimer, float aRate, bool aForce)
{
    Rate::Plain(apTimer, aRate, aForce);
}
void FadeWeather(Sky* apSky, TESWeather* apWeather, bool aOverride, bool aAccelerate)
{
    Weather::Plain(apSky, apWeather, aOverride, aAccelerate);
}
void BeginRest(const FxDelegateArgs& aArgs)
{
    Confirm::Plain(aArgs);
}
} // namespace Hooks
