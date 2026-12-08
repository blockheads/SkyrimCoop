#include <BSTimer.h>
#include <time/TimeScaleEvent.h>
#include <core/World.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <HookSwitch.h>
#include <Functions/Core.h>
#include <TimeCalls.h>

BSTimer* BSTimer::Get() noexcept
{
    POINTER_SKYRIMSE(BSTimer, s_instance, 410196);
    return s_instance.Get();
}

namespace
{
float s_wanted = 1.f; // what this game's engine last asked for
float s_shared = 1.f; // the other players' slowest

// A kill cam (its camera shot's globalTimeMult), Slow Time, a bow zoom, `sgtm`: every game slows with it.
struct SetGlobalTimeMultiplier : Hooks::Detour<68245>
{
    static void Hook(BSTimer* apThis, float aMultiplier, bool aArg2)
    {
        if (aMultiplier != s_wanted)
        {
            s_wanted = aMultiplier;
            if (World::Connected()) // also off the main thread (a guest's death)
                World::Post(TimeScaleEvent{aMultiplier});
        }
        Real(apThis, std::min(s_wanted, s_shared), aArg2);
    }

    // Skyrim's own multiplier, past this hook: the party's shared one (TimeCalls::SetSharedMultiplier).
    static void Plain(BSTimer* apThis, float aMultiplier, bool aArg2)
    {
        Real(apThis, aMultiplier, aArg2);
    }
};

Hooks::Initializer s_timerHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<SetGlobalTimeMultiplier>(); // BSTimer::SetGlobalTimeMultiplier
    });
} // namespace

void TimeCalls::SetSharedMultiplier(float aMultiplier) noexcept
{
    s_shared = aMultiplier;
    ::SetGlobalTimeMultiplier::Plain(BSTimer::Get(), std::min(s_wanted, s_shared), false);
}
