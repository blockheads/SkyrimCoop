#include "Sky/Sky.h"
#include <TES.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/References.h>
#include <Functions/World.h>
#include <TimeCalls.h>


namespace
{
struct SetWeather : Hooks::Detour<26241>
{
    static void Hook(Sky* apThis, TESWeather* apWeather, bool abOverride, bool abAccelerate)
    {
        if (!abOverride)
            Sky::s_pSetWeather = apWeather;
        Real(apThis, apWeather, abOverride, abAccelerate);
    }

    // Skyrim's own weather, past this hook: the host's (Sky::FadeTo).
    static void Plain(Sky* apThis, TESWeather* apWeather, bool abOverride, bool abAccelerate)
    {
        Real(apThis, apWeather, abOverride, abAccelerate);
    }
};

struct ForceWeather : Hooks::Detour<26243>
{
    static void Hook(Sky* apThis, TESWeather* apWeather, bool abOverride)
    {
        if (!abOverride)
            Sky::s_pSetWeather = apWeather;
        Real(apThis, apWeather, abOverride);
    }
};

struct UpdateWeather : Hooks::Detour<26231>
{
    static void Hook(Sky* apThis)
    {
        // A held override never ages out (26231 drops one after the climate's interval, or at once when the hour went
        // back: a guest's clock set to the host's), once its fade is done.
        if (Sky::s_pHeldWeather && apThis->pOverrideWeather == Sky::s_pHeldWeather && !apThis->pLastWeather)
            apThis->lastWeatherUpdate = apThis->currentGameHour;
        Real(apThis);
        if (Sky::s_pSetWeather && Sky::PlayerWeatherRegion())
            Sky::s_pSetWeather = nullptr;
    }
};

Hooks::Initializer s_skyHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<SetWeather>();
        Hooks::Install<ForceWeather>();
        Hooks::Install<UpdateWeather>();
    });
} // namespace

void TimeCalls::FadeTo(Sky& aSky, TESWeather* apWeather, bool aOverride) noexcept
{
    ::SetWeather::Plain(&aSky, apWeather, aOverride, false);
}
