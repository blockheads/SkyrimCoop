#include <time/GuestClock.h>
#include <TimeManager.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <travel/FastTravelEvent.h>
#include <PlayerCharacter.h>
#include <TESObjectREFR.h>
#include <core/World.h>

#include <utility>
#include <HookSwitch.h>
#include <ScopedSet.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>

TimeData* TimeData::Get() noexcept
{
    POINTER_SKYRIMSE(TimeData*, s_instance, 400447);
    return *s_instance.Get();
}

namespace
{
thread_local bool s_fastTravel = false;
struct FastTravel : Hooks::Detour<40445>
{
    static uintptr_t Hook(PlayerCharacter* apPlayer, TESObjectREFR* apMarker, bool aAutoSave)
    {
        const ScopedSet cTravelling(s_fastTravel, true);
        return Real(apPlayer, apMarker, aAutoSave);
    }
};

// A guest running the host's clock simulates no time of its own; it posts a fast travel's hours (FastTravelEvent).
struct SimulateTime : Hooks::Detour<36291>
{
    static void Hook(TimeData* apData, float aMultiplier)
    {
        if (s_fastTravel && !GuestClock::GameClockRuns() && apData->TimeScale)
            World::Post(FastTravelEvent{aMultiplier * apData->TimeScale->f / 3600.f});
        if (GuestClock::GameClockRuns())
        {
            Real(apData, aMultiplier);
        }
    }

    // Skyrim's own time passing, past this hook: the host's advance (TimeData::Advance).
    static void Plain(TimeData* apData, float aMultiplier)
    {
        Real(apData, aMultiplier);
    }
};

Hooks::Initializer s_loadingScreenHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<FastTravel>();
        Hooks::Install<SimulateTime>();
    });
} // namespace

void TimeData::Advance(float aGameHours) noexcept
{
    if (TimeScale && TimeScale->f > 0.f)
        ::SimulateTime::Plain(this, aGameHours * 3600.f / TimeScale->f);
}
