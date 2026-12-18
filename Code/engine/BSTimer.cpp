#include <BSTimer.h>
#include <VersionDb.h>
#include <Functions/Core.h>

BSTimer* BSTimer::Get() noexcept
{
    POINTER_SKYRIMSE(BSTimer, s_instance, 410196);
    return s_instance.Get();
}

float BSTimer::RequestedRate() noexcept
{
    POINTER_SKYRIMSE(float, s_requested, 388443);
    return s_requested.Get() ? *s_requested : 1.f;
}
