#include <cmath>
#include <combat/rules/Hits.h>

namespace Coop
{
namespace
{
bool PlayerSide(CombatSide aSide)
{
    return aSide == CombatSide::Here || aSide == CombatSide::OtherPlayer;
}
} // namespace

bool AttackCredit(CombatSide aAttacker, CombatSide aVictim)
{
    return !PlayerSide(aAttacker) || !PlayerSide(aVictim);
}

bool FellowRiders(CombatSide aFirst, CombatSide aSecond, uint32_t aFirstMount, uint32_t aSecondMount)
{
    return aFirstMount && aFirstMount == aSecondMount && PlayerSide(aFirst) && PlayerSide(aSecond);
}

bool PlayerFinisher(CombatSide aAttacker, CombatSide aVictim, bool aDead)
{
    // The host judges the real attack. A queued presentation on a guest can run with no killer.
    return (aAttacker == CombatSide::OtherPlayer && aVictim == CombatSide::Npc) ||
           (aVictim == CombatSide::NpcCopy && aDead);
}

HitRoute JudgeHit(CombatSide aAttacker, CombatSide aVictim, bool aTogether, bool aReflection)
{
    if (aTogether || aVictim == CombatSide::UnboundCopy)
        return HitRoute::Ignore;
    // DealDamage can reflect onto the swinger after ProcessHit has returned.
    if (aReflection)
        return aVictim == CombatSide::Here || aVictim == CombatSide::Npc ? HitRoute::Native : HitRoute::Ignore;
    if (aAttacker == CombatSide::OtherPlayer)
        return HitRoute::Ignore;
    if (aVictim == CombatSide::OtherPlayer || aVictim == CombatSide::NpcCopy)
        return aAttacker == CombatSide::Here ? HitRoute::Relay : HitRoute::Ignore;
    if (aAttacker == CombatSide::NpcCopy && aVictim != CombatSide::Here)
        return HitRoute::Ignore;
    return HitRoute::Native;
}

bool AcceptStrike(PlayerId aSender, const Strike& aHit, uint64_t aLast, const ActorFacts& aAttacker,
                  const ActorFacts& aVictim, ActionId aRide, ActionId aOtherRide)
{
    return aAttacker.player && aAttacker.alive && aAttacker.owner == aSender && aAttacker.body == aHit.attacker &&
           aVictim.alive && aVictim.body == aHit.victim && aVictim.owner != aSender &&
           (!aVictim.use || aVictim.use->role != Role::Victim) && (aRide == ActionId{} || aRide != aOtherRide) &&
           aHit.sequence > aLast && std::isfinite(aHit.damage) && aHit.damage >= 0 && std::isfinite(aHit.stagger) &&
           aHit.stagger >= 0 && (aHit.damage > 0 || aHit.stagger > 0 || aHit.contact) &&
           (!aHit.contact || (aHit.contact->flags <= 15 && aHit.contact->weapon < 0xff000000));
}

bool ShowsHealth(bool aAsked, float aBefore, float aNow)
{
    return !aAsked || aNow < aBefore;
}

HitReaction React(FriendlyHits& aHits, uint64_t aNow, std::optional<int32_t> aAllowed)
{
    if (!aAllowed)
        return HitReaction::Native;
    if (aHits.count && aNow - aHits.last < 250)
        return HitReaction::None;
    if (aNow - aHits.last > 30000)
        aHits.count = 0;
    aHits.last = aNow;
    ++aHits.count;
    return *aAllowed <= 0 || aHits.count > static_cast<uint32_t>(*aAllowed) ? HitReaction::Anger : HitReaction::None;
}
} // namespace Coop
