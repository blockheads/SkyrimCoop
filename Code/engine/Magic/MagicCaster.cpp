#include "Magic/MagicCaster.h"
#include <VersionDb.h>

void MagicCaster::InterruptCast() noexcept
{
    using TInterruptCast = void(MagicCaster*);

    POINTER_SKYRIMSE(TInterruptCast, s_interruptCast, 34408);

    s_interruptCast(this);
}

void MagicCaster::FinishCast() noexcept
{
    using TFinishCast = void(MagicCaster*);

    POINTER_SKYRIMSE(TFinishCast, s_finishCast, 34435);

    s_finishCast(this);
}
