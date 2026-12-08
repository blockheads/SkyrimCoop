#include <time/GuestClock.h>
#include <TimeManager.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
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
Hooks::TrampolineOf<36291> RealSimulateTime;
thread_local bool s_fastTravel = false;
} // namespace
namespace
{
Hooks::TrampolineOf<40445> RealFastTravel;

uintptr_t HookFastTravel(PlayerCharacter* apPlayer, TESObjectREFR* apMarker, bool aAutoSave)
{
    const ScopedSet cTravelling(s_fastTravel, true);
    return RealFastTravel(apPlayer, apMarker, aAutoSave);
}
} // namespace

void TimeData::Advance(float aGameHours) noexcept
{
    if (TimeScale && TimeScale->f > 0.f)
        RealSimulateTime(this, aGameHours * 3600.f / TimeScale->f);
}

namespace
{
// in SP mode we let the client handle its own time simulation
void HookSimulateTime(TimeData* apData, float aMultiplier)
{
    if (s_fastTravel && !GuestClock::GameClockRuns() && apData->TimeScale)
        World::Post(FastTravelEvent{aMultiplier * apData->TimeScale->f / 3600.f});
    if (GuestClock::GameClockRuns())
    {
        RealSimulateTime(apData, aMultiplier);
    }
}

Hooks::Initializer s_loadingScreenHooks(
    []
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(40445, RealFastTravel, HookFastTravel);
        HOOK_ID(36291, RealSimulateTime, HookSimulateTime);
    });
} // namespace
