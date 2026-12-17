#include <BSCore/LockOrder.h>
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
        TravelScope scope;
        const auto step = s_travel.before ? s_travel.before(apPlayer, scope) : TravelStep::Run;
        if (step == TravelStep::Skip)
            return 0;
        const auto moved = Real(apPlayer);
        if (step == TravelStep::Track && s_travel.after)
            s_travel.after(moved, scope);
        return moved;
    }
};

Initializer s_travelHooks([] {
    LockOrder::IgnoreFrames(EntryOf<ProcessQueuedTravel>());
    Install<ProcessQueuedTravel>();
    Install<CanFastTravel>();
});
} // namespace

void SetTravelCallbacks(TravelCallbacks aCallbacks)
{
    s_travel = aCallbacks;
}
} // namespace Hooks
