#include <AI/KnockState.h>
#include <Actor.h>
#include <items/Overrides.h>
#include <Functions/Actor.h>

void PrepareCopyGetUp(Actor& aActor) noexcept
{
    ENGINE_FUNCTION(s_beginGetUp, 40150);
    const ScopedReferencesOverride engineMoves;
    s_beginGetUp(&aActor, false);
}
