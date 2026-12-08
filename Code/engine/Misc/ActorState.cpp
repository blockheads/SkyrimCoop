#include "Misc/ActorState.h"
#include <VersionDb.h>
#include <Functions/Actor.h>

bool ActorState::SetWeaponDrawn(bool aDraw) noexcept
{
    ENGINE_FUNCTION(setWeaponState, 38979);

    return setWeaponState(this, aDraw);
}
