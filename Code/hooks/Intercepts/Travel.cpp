#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Travel.h>

namespace Hooks
{
namespace
{
TravelCallbacks s_travel{};

struct CanFastTravel : Detour<40444>
{
    static bool Hook(PlayerCharacter* apPlayer, bool aQuery)
    {
        const auto allowed = Real(apPlayer, aQuery);
        if (s_travel.permission)
            s_travel.permission(aQuery, allowed);
        return allowed;
    }
};

struct ProcessQueuedTravel : Detour<40438>
{
    static uintptr_t Hook(PlayerCharacter* apPlayer)
    {
        return s_travel.process ? s_travel.process(apPlayer, &Real) : Real(apPlayer);
    }
};

Initializer s_travelHooks([] {
    Install<ProcessQueuedTravel>();
    Install<CanFastTravel>();
});
} // namespace

void SetTravelCallbacks(TravelCallbacks aCallbacks)
{
    s_travel = aCallbacks;
}
} // namespace Hooks
