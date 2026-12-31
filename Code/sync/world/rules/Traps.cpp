#include <cmath>
#include <core/rules/Location.h>
#include <world/rules/Activation.h>
#include <world/rules/Traps.h>

namespace Coop
{
TrapStep ContactStep(bool aHost, bool aOwn, bool aRelayed)
{
    if (aHost && aRelayed)
        return TrapStep::Native;
    if (!aOwn)
        return TrapStep::Drop;
    return aHost ? TrapStep::Native : TrapStep::Send;
}

TrapStep HitStep(bool aHost, bool aOwn)
{
    if (!aHost)
        return TrapStep::Drop;
    return aOwn ? TrapStep::Native : TrapStep::Send;
}

bool HasTrapVectors(TrapTouch::Kind aKind)
{
    // 26068 leaves the actor pointer and uninitialized stack data in both stop vectors.
    return aKind == TrapTouch::Start || aKind == TrapTouch::Hit;
}

bool AcceptTouch(PlayerId aSender, const ActorFacts& aActor, const TrapTouch& aTouch)
{
    return aActor.alive && aActor.OwnedBy(aSender, aTouch.target) && ValidObject(aTouch.trap) &&
           aTouch.kind <= TrapTouch::Hit && Finite(aTouch.velocity) && Finite(aTouch.position);
}

bool AcceptBlow(const TrapBlow& aHit)
{
    return ValidObject(aHit.trap) && aHit.target.actor != SubjectId{} && std::isfinite(aHit.damage) &&
           std::isfinite(aHit.push) && std::isfinite(aHit.stagger) && Finite(aHit.velocity) && Finite(aHit.position);
}

bool AcceptBlast(const ScriptBlast& aBlast)
{
    return IsFileForm(aBlast.base) && aBlast.site.WellFormed();
}

bool BlastFresh(uint64_t aReceived, uint64_t aNow)
{
    return aNow >= aReceived && aNow - aReceived <= 1000;
}
} // namespace Coop
