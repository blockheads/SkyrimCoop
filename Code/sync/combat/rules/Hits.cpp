#include <cmath>
#include <combat/rules/Groups.h>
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

std::optional<WeaponContact> ContactSample::Evidence(HitRoute aRoute, bool aRecorded) const
{
    if (aRoute != HitRoute::Relay || aRecorded || !victim || !hitter || projectile)
        return {};
    // The first matching physical event supplies only a stable form and the four contact flags.
    return WeaponContact{source < 0xff000000 ? source : 0u, static_cast<uint8_t>(flags & 15)};
}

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

bool HasImpact(const Strike& aHit)
{
    return aHit.damage > 0 || aHit.stagger > 0 || aHit.contact;
}

bool BlockHealing(ActorMode aMode, bool aHeals)
{
    // Its owner publishes the pool.
    return aHeals && aMode != ActorMode::Local;
}

DamageStep JudgeDamage(const DamageFacts& aFacts)
{
    if (aFacts.protect)
        return DamageStep::Block;
    if (aFacts.effect || aFacts.route == HitRoute::Native)
        return aFacts.mode == ActorMode::Local ? DamageStep::Native : DamageStep::Block;
    const bool relay =
        aFacts.route == HitRoute::Relay && aFacts.playing && !aFacts.killMove && !aFacts.invulnerable;
    return relay ? DamageStep::Relay : DamageStep::Block;
}

bool UsesPlayerDifficulty(CombatSide aVictim)
{
    // 26503 selects the incoming multiplier by comparing its argument to
    // g_thePlayer. Another player's native body here is a Character.
    return PlayerSide(aVictim);
}

bool RecordsInjury(CombatSide aAttacker, CombatSide aVictim, float aChange)
{
    return aChange < 0 && PlayerSide(aAttacker) && aVictim == CombatSide::Npc;
}

bool IgnoreAttack(CombatSide aAttacker, CombatSide aVictim, bool aReacting)
{
    return !aReacting && (aAttacker == CombatSide::OtherPlayer || aVictim == CombatSide::OtherPlayer ||
                          aVictim == CombatSide::NpcCopy);
}

HitTolerance JudgeTolerance(const ToleranceFacts& aFacts)
{
    constexpr int32_t cAlly = 2, cFriend = 3;
    if (aFacts.relation != cAlly && aFacts.relation != cFriend && !aFacts.commanded)
        return {};
    if (aFacts.forgiving)
        return {ToleranceSource::Fixed, 1000};
    if (aFacts.relation == cFriend)
        return {aFacts.fighting ? ToleranceSource::FriendFighting : ToleranceSource::Friend};
    return {aFacts.fighting ? ToleranceSource::AllyFighting : ToleranceSource::Ally};
}

bool CanFinishStrike(const StrikeTarget& aTarget)
{
    return aTarget.current && !aTarget.dead && !aTarget.protect && !aTarget.killMove;
}

bool CanStrike(const StrikeTarget& aTarget)
{
    return CanFinishStrike(aTarget) && !aTarget.invulnerable && !aTarget.god && !aTarget.together &&
           aTarget.mode == ActorMode::Local;
}

StrikeReceipt ReceiveStrike(PlayerId aSender, const Strike& aHit, uint64_t aLast, const ActorFacts& aAttacker,
                            const ActorFacts& aVictim, ActionId aRide, ActionId aOtherRide)
{
    if (!aAttacker.player || aAttacker.owner != aSender || aAttacker.body != aHit.attacker || aHit.sequence <= aLast)
        return {};
    // Even a refused strike is spent. It must not become valid after a dismount or pair release.
    return {true, AcceptStrike(aSender, aHit, aLast, aAttacker, aVictim, aRide, aOtherRide)};
}

StrikeRelay RelayStrike(const CopyView& aView, const Strike& aHit, bool aPlaying, uint64_t aNow)
{
    const auto* victim = LivingCombatant(aView, aHit.victim);
    if (!aPlaying || aHit.attacker != aView.local || !victim || victim->owner == aView.here)
        return {};
    if (victim->player)
        return {true, {}};
    return {true, HealthMeter{aHit.victim, victim->actor.state.health.current, aNow + 1500}};
}

MeterStep StepMeter(const CopyView& aView, const HealthMeter& aMeter, uint64_t aNow)
{
    const auto* target = LivingCombatant(aView, aMeter.body);
    if (!target || aNow >= aMeter.until)
        return MeterStep::Drop;
    if (!aMeter.shown)
        return MeterStep::Show;
    // EnemyHealth can refuse a full-health copy. Retry once on the actual pool write.
    return target->actor.state.health.current < aMeter.before ? MeterStep::ShowLast : MeterStep::Wait;
}

DeliveryPlan PlanDelivery(const CopyView& aView, const Strike& aHit, uint64_t aUntil, bool aWaiting, uint64_t aNow)
{
    const auto* victim = LivingCombatant(aView, aHit.victim);
    if (!victim || victim->owner != aView.here || !LivingCombatant(aView, aHit.attacker))
        return {DeliveryStep::Drop};
    const auto until = aUntil ? aUntil : aNow + 1000;
    if (aNow >= until)
        return {DeliveryStep::Expire};
    // Later hits on the same victim keep their order.
    if (aWaiting)
        return {DeliveryStep::Wait, until};
    return {DeliveryStep::Apply, until, !victim->player && aHit.damage > 0};
}

ReactionRecord RecordReaction(HitResult aResult, HitReaction aReaction, const FriendlyHits& aHits)
{
    if (aResult != HitResult::Applied)
        return ReactionRecord::Keep;
    if (aReaction == HitReaction::Anger)
        return ReactionRecord::Anger;
    return aHits.count ? ReactionRecord::Count : ReactionRecord::Keep;
}

bool ForgetHits(const FriendlyHits& aHits, uint64_t aNow)
{
    return aNow - aHits.last > 30000;
}

bool AcceptStrike(PlayerId aSender, const Strike& aHit, uint64_t aLast, const ActorFacts& aAttacker,
                  const ActorFacts& aVictim, ActionId aRide, ActionId aOtherRide)
{
    return aAttacker.player && aAttacker.alive && aAttacker.owner == aSender && aAttacker.body == aHit.attacker &&
           aVictim.alive && aVictim.body == aHit.victim && aVictim.owner != aSender &&
           (!aVictim.use || aVictim.use->role != Role::Victim) && (aRide == ActionId{} || aRide != aOtherRide) &&
           aHit.sequence > aLast && std::isfinite(aHit.damage) && aHit.damage >= 0 && std::isfinite(aHit.stagger) &&
           aHit.stagger >= 0 && HasImpact(aHit) &&
           (!aHit.contact || (aHit.contact->flags <= 15 && aHit.contact->weapon < 0xff000000));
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
