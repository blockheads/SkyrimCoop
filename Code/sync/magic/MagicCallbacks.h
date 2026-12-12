#pragma once
#include <magic/MagicTypes.h>

namespace Coop
{
struct MagicCallbacks
{
    virtual ~MagicCallbacks() = default;
    virtual void Post(MagicEvent aEvent) = 0;
    virtual void Changed(ActorLife aBody) = 0;
    static SpellLandingStep Landing(const LandingFacts& aFacts);
    static CastingStep Casting(const CastFacts& aCast);
    static ShotStep Shot(SpellSide aSide, bool aChannel, bool aGuest, uint32_t aSpell);
    static bool Flash(bool aHasArt, bool aNoHit, bool aPersist, float aDuration, bool aFireAndForget);
};
} // namespace Coop
