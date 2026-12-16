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

ContactPlan TrapContact(bool aHost, bool aRelayed, bool aFollowing, std::optional<ActorKey> aCopy,
                        bool aDriving, bool aPlayer)
{
    const auto horse = aDriving ? aCopy : std::nullopt;
    const bool owned = aHost ? !aCopy && !aFollowing : aPlayer || horse.has_value();
    return {ContactStep(aHost, owned, aRelayed), horse ? std::optional{horse->body} : std::nullopt};
}

bool ReportContact(bool aDead, uint32_t aType)
{
    return !aDead && aType <= TrapTouch::Hit;
}

TrapStep TrapHit(bool aHost, bool aRelayed, const std::optional<ActorKey>& aCopy)
{
    if (aRelayed && !aHost)
        return TrapStep::Native;
    return HitStep(aHost, !aCopy);
}

bool QueueTouch(PlayerId aHere, PlayerId aSender, const ActorFacts& aActor, const TrapTouch& aTouch)
{
    return aSender != aHere && AcceptTouch(aSender, aActor, aTouch);
}

std::optional<TrapTouch> LocalTouch(TrapTouch aTouch, ActorLife aPlayer, ObjectId aId)
{
    if (!ValidObject(aId))
        return {};
    aTouch.trap = aId;
    if (aTouch.target == ActorLife{})
        aTouch.target = aPlayer;
    return aTouch;
}

bool TouchLiveTrap(const std::optional<ObjectFacts>& aHere)
{
    return aHere && aHere->base && !aHere->state.flags.deleted && !aHere->state.flags.disabled;
}

std::optional<PlayerId> BlowRecipient(const TrapBlow& aHit, const std::pair<ActorLife, PlayerId>* apOwner,
                                      PlayerId aHere)
{
    if (apOwner && apOwner->first == aHit.target && apOwner->second != aHere && AcceptBlow(aHit))
        return apOwner->second;
    return {};
}

bool LocalBlow(const TrapBlow& aHit, ActorLife aPlayer)
{
    return aHit.target == aPlayer;
}
} // namespace Coop
