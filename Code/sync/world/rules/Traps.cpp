#include <algorithm>
#include <cmath>
#include <world/rules/Activation.h>
#include <world/rules/Traps.h>

namespace Coop
{
namespace
{
bool Finite(const std::array<float, 3>& aVector)
{
    return std::ranges::all_of(aVector, [](float v) { return std::isfinite(v); });
}
} // namespace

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
    return aActor.owner == aSender && aActor.alive && aActor.body == aTouch.target && ValidObject(aTouch.trap) &&
           aTouch.kind <= TrapTouch::Hit && Finite(aTouch.velocity) && Finite(aTouch.position);
}

bool AcceptBlow(const TrapBlow& aHit)
{
    return ValidObject(aHit.trap) && aHit.target.actor != SubjectId{} && std::isfinite(aHit.damage) &&
           std::isfinite(aHit.push) && std::isfinite(aHit.stagger) && Finite(aHit.velocity) && Finite(aHit.position);
}

bool AcceptBlast(const ScriptBlast& aBlast)
{
    return aBlast.base != 0 && aBlast.base < 0xff000000 && aBlast.site.WellFormed();
}

bool BlastFresh(uint64_t aReceived, uint64_t aNow)
{
    return aNow >= aReceived && aNow - aReceived <= 1000;
}
} // namespace Coop
