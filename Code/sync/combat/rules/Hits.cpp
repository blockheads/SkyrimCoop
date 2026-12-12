#include <cmath>
#include <combat/rules/Hits.h>

namespace Coop
{
bool FellowRiders(CombatSide aFirst, CombatSide aSecond, uint32_t aFirstMount, uint32_t aSecondMount)
{
    const auto player = [](CombatSide aSide) { return aSide == CombatSide::Here || aSide == CombatSide::OtherPlayer; };
    return aFirstMount && aFirstMount == aSecondMount && player(aFirst) && player(aSecond);
}

HitRoute JudgeHit(CombatSide aAttacker, CombatSide aVictim, bool aTogether, bool aReflection)
{
    if (aTogether)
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
                  const ActorFacts& aVictim)
{
    return aAttacker.player && aAttacker.alive && aAttacker.owner == aSender && aAttacker.body == aHit.attacker &&
           aVictim.alive && aVictim.body == aHit.victim && aVictim.owner != aSender &&
           (!aVictim.use || aVictim.use->role != Role::Victim) &&
           (!aAttacker.use || !aVictim.use || aAttacker.use->action != aVictim.use->action) && aHit.sequence > aLast &&
           std::isfinite(aHit.damage) && aHit.damage >= 0 && std::isfinite(aHit.stagger) && aHit.stagger >= 0 &&
           (aHit.damage > 0 || aHit.stagger > 0);
}

bool Retaliate(FriendlyHits& aHits, uint64_t aNow, int32_t aAllowed)
{
    if (aAllowed <= 0)
        return true;
    if (aHits.count && aNow - aHits.last < 250)
        return false;
    if (aNow - aHits.last > 30000)
        aHits.count = 0;
    aHits.last = aNow;
    return ++aHits.count > static_cast<uint32_t>(aAllowed);
}
} // namespace Coop
