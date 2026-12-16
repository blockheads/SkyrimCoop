#include <BSCore/LockOrder.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Travel.h>

namespace Hooks
{
namespace
{
TravelCallback* s_process{};
TravelPermission* s_permission{};

struct CanFastTravel : Detour<40444>
{
    static bool Hook(PlayerCharacter* apPlayer, bool aQuery)
    {
        const auto allowed = Real(apPlayer, aQuery);
        if (s_permission)
            s_permission(aQuery, allowed);
        return allowed;
    }
};

struct ProcessQueuedTravel : Detour<40438>
{
    static uintptr_t Hook(PlayerCharacter* apPlayer)
    {
        return s_process ? s_process(apPlayer, &Real) : Real(apPlayer);
    }
};

Initializer s_travel([] {
    LockOrder::IgnoreFrames(EntryOf<ProcessQueuedTravel>());
    Install<ProcessQueuedTravel>();
    Install<CanFastTravel>();
});
} // namespace

void SetTravelCallbacks(TravelCallback* apCallback, TravelPermission* apPermission)
{
    s_process = apCallback;
    s_permission = apPermission;
}
} // namespace Hooks
