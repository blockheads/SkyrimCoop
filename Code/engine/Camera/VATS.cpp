#include <Camera/VATS.h>
#include <VersionDb.h>
#include <Functions/Interface.h>

VATS* VATS::Get() noexcept
{
    POINTER_SKYRIMSE(VATS*, s_instance, 400883);
    return *s_instance.Get();
}

void VATS::End() noexcept
{
    ENGINE_FUNCTION(s_setMode, 44282);
    s_setMode.Get()(this, kNone);
}
