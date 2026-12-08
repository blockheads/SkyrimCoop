#include "Magic/MagicCaster.h"
#include <VersionDb.h>
#include <Functions/Magic.h>

void MagicCaster::InterruptCast() noexcept
{
    ENGINE_FUNCTION(s_interruptCast, 34408);

    s_interruptCast(this);
}

void MagicCaster::FinishCast() noexcept
{
    ENGINE_FUNCTION(s_finishCast, 34435);

    s_finishCast(this);
}
