#include <BSTimer.h>
#include <VersionDb.h>
#include <Functions/Core.h>

BSTimer* BSTimer::Get() noexcept
{
    POINTER_SKYRIMSE(BSTimer, s_instance, 410196);
    return s_instance.Get();
}
