#include <Functions/Core.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/WorldVisuals.h>

namespace Hooks
{
namespace
{
WorldVisualCallbacks s_callbacks{};

struct StartVisual : Detour<41386>
{
    static constexpr bool kRecorded = false;
    static void Hook(ProcessLists* apLists, BSTempEffect* apEffect)
    {
        if (s_callbacks.play)
            s_callbacks.play(apEffect);
        Real(apLists, apEffect);
    }
};

template <uint32_t Id> struct StopVisual : Detour<Id>
{
    static void Hook(ProcessLists* apLists, TESObjectREFR* apRef, TESForm* apForm)
    {
        Detour<Id>::Real(apLists, apRef, apForm);
        if (s_callbacks.stop)
            s_callbacks.stop(apRef, apForm);
    }
};

// Every temp effect at once, from Game.ClearTempEffects or the quit teardown (41398).
struct ClearVisuals : Detour<41398>
{
    static constexpr bool kRecorded = false;
    static void Hook(ProcessLists* apLists)
    {
        if (s_callbacks.clear)
            s_callbacks.clear();
        Real(apLists);
    }
};

Initializer s_hook([] {
    Install<ClearVisuals>();
    Install<StartVisual>();
    Install<StopVisual<41395>>();
    Install<StopVisual<41396>>();
});
} // namespace

void SetWorldVisualCallbacks(WorldVisualCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}
} // namespace Hooks
