#include <BSTimer.h>
#include <time/TimeScaleEvent.h>
#include <core/World.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Core.h>

namespace
{
Hooks::TrampolineOf<68245> RealSetGlobalTimeMultiplier;

float s_wanted = 1.f; // what this game's engine last asked for
float s_shared = 1.f; // the other players' slowest
} // namespace

BSTimer* BSTimer::Get() noexcept
{
    POINTER_SKYRIMSE(BSTimer, s_instance, 410196);
    return s_instance.Get();
}

void BSTimer::SetSharedMultiplier(float aMultiplier) noexcept
{
    s_shared = aMultiplier;
    RealSetGlobalTimeMultiplier(Get(), std::min(s_wanted, s_shared), false);
}

namespace
{
// A kill cam (its camera shot's globalTimeMult), Slow Time, a bow zoom, `sgtm`: every game slows with it.
void HookSetGlobalTimeMultiplier(BSTimer* apThis, float aMultiplier, bool aArg2)
{
    if (aMultiplier != s_wanted)
    {
        s_wanted = aMultiplier;
        if (World::Connected()) // also off the main thread (a guest's death)
            World::Post(TimeScaleEvent{aMultiplier});
    }
    RealSetGlobalTimeMultiplier(apThis, std::min(s_wanted, s_shared), aArg2);
}

Hooks::Initializer s_timerHooks(
    []
    {
        const HookGate cGate(__FILE__);
        HOOK_ID(68245, RealSetGlobalTimeMultiplier, HookSetGlobalTimeMultiplier); // BSTimer::SetGlobalTimeMultiplier
    });
} // namespace
