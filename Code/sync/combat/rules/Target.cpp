#include <algorithm>
#include <cmath>
#include <combat/rules/Groups.h>
#include <combat/rules/Target.h>

namespace Coop
{
namespace
{
constexpr uint64_t kRecentHit = 3000;
constexpr uint64_t kDamageMemory = 30000;
constexpr uint64_t kAnger = 30000;

float Recent(const Harm& aHarm, uint64_t aNow)
{
    const auto age = aNow - aHarm.tick;
    return age >= kDamageMemory ? 0.f : aHarm.amount * std::exp2(-static_cast<float>(age) / 5000.f);
}

bool PlayerSide(CombatSide aSide)
{
    return aSide == CombatSide::Here || aSide == CombatSide::OtherPlayer;
}

bool LivingPlayer(const CopyView& aView, ActorLife aBody)
{
    const auto* actor = LivingCombatant(aView, aBody);
    return actor && actor->player;
}
} // namespace

bool KeepPardon(const CopyView& aView, ActorLife aFighter, const Fight* apFight)
{
    // Skyrim takes time to leave combat after 41340. Do not give the paid guard its target back.
    return apFight && apFight->body == aFighter && apFight->state && LivingCombatant(aView, aFighter);
}

bool CountsInjury(const CopyView& aView, const Strike& aHit)
{
    return LivingCombatant(aView, aHit.victim) && LivingPlayer(aView, aHit.attacker);
}

bool BecomesEnemy(const CopyView& aView, const Fight& aFight, bool aPardoned)
{
    const auto* actor = LivingCombatant(aView, aFight.body);
    return actor && !actor->player && aFight.state && !aPardoned &&
           std::ranges::any_of(aFight.enemies, [&](ActorLife aBody) { return LivingPlayer(aView, aBody); });
}

Enemy RefreshEnemy(const CopyView& aView, const Enemy& aEnemy, const Fight* apFight, uint64_t aNow)
{
    Enemy next = aEnemy;
    const bool active = apFight && apFight->body == next.npc && apFight->state;
    const bool targetsPlayer = active && std::ranges::any_of(apFight->enemies, [&](ActorLife aTarget) {
        return LivingPlayer(aView, aTarget);
    });
    // Anger lasts until it finds a player, or loses the one who caused it.
    if (targetsPlayer || !LivingCombatant(aView, next.angeredBy))
        next.angerUntil = 0;
    next.hostile = PursuesPlayers(next, active, targetsPlayer, active && apFight->enemies.empty(), aNow);
    std::erase_if(next.injuries, [&](const Harm& aHit) {
        return !KeepInjury(aHit.tick, aNow, active) || !LivingCombatant(aView, aHit.player);
    });
    return next;
}

bool ForgetEnemy(const Enemy& aEnemy)
{
    return !aEnemy.hostile && aEnemy.injuries.empty();
}

Enemy AngerEnemy(const Enemy* apEnemy, const Strike& aHit, uint64_t aNow)
{
    Enemy next = apEnemy ? *apEnemy : Enemy{};
    next.npc = aHit.victim;
    next.hostile = true;
    next.angeredBy = aHit.attacker;
    next.angerUntil = aNow + kAnger;
    return next;
}

bool Provoked(const Enemy* apEnemy, ActorLife aNpc, CombatSide aSide, CombatSide aOther, bool aOtherDead, bool aAngered)
{
    if (aSide != CombatSide::Npc || !PlayerSide(aOther) || aOtherDead)
        return false;
    return aAngered || (apEnemy && apEnemy->npc == aNpc && apEnemy->hostile);
}

bool MayRetarget(const Retarget& aFacts, const Enemy* apEnemy)
{
    // No override when Skyrim chose an NPC, e.g. a summoned creature or follower.
    return aFacts.side == CombatSide::Npc && !aFacts.dead && !aFacts.inScene && !aFacts.attacking && apEnemy &&
           apEnemy->npc == aFacts.npc && PlayerSide(aFacts.chosen);
}

bool NeedsSight(const Candidate& aPlayer)
{
    // Detection already answers for the rest. A hidden player is never found by sight alone.
    return !aPlayer.dead && !aPlayer.unavailable && !aPlayer.invisible && !aPlayer.sneaking &&
           (aPlayer.lost || !aPlayer.known || aPlayer.detection <= 0);
}

bool PursuesPlayers(const Enemy& aEnemy, bool aFighting, bool aTargetsPlayer, bool aEmpty, uint64_t aNow)
{
    // HostCombat removes a dead target before detection offers its replacement.
    // A fight against only NPCs must not acquire a party target this way.
    return aNow < aEnemy.angerUntil || (aFighting && (aTargetsPlayer || (aEmpty && aEnemy.hostile)));
}

bool KeepInjury(uint64_t aTick, uint64_t aNow, bool aFighting)
{
    return aNow - aTick < (aFighting ? kDamageMemory : kRecentHit);
}

void Hurt(Enemy& aEnemy, ActorLife aPlayer, float aDamage, uint64_t aNow)
{
    if (!std::isfinite(aDamage) || aDamage <= 0)
        return;
    for (auto& injury : aEnemy.injuries)
        if (injury.player == aPlayer)
        {
            injury = {aPlayer, Recent(injury, aNow) + aDamage, aNow};
            return;
        }
    aEnemy.injuries.push_back({aPlayer, aDamage, aNow});
}

ActorLife ChooseTarget(const Enemy& aEnemy, ActorLife aCurrent, std::span<const Candidate> aPlayers, uint64_t aNow)
{
    const Candidate* best = nullptr;
    float most{};
    float current{};
    for (const auto& player : aPlayers)
    {
        if (player.dead || player.unavailable || player.invisible || (player.sneaking && player.detection <= 0) ||
            !std::isfinite(player.distance) || player.distance < 0)
            continue;
        const auto hit = std::ranges::find(aEnemy.injuries, player.player, &Harm::player);
        const auto damage = hit == aEnemy.injuries.end() ? 0.f : Recent(*hit, aNow);
        const bool held = player.player == aCurrent;
        const bool detected =
            !player.lost && ((player.detection > 0 && (player.stealth <= 0 || player.known)) || (held && player.known));
        if (!detected && !(player.visible && !player.sneaking && (held || damage > 0)))
            continue;
        if (held)
            current = damage;
        if (!best || damage > most ||
            (damage == most && (player.distance < best->distance || (player.distance == best->distance && held))))
        {
            best = &player;
            most = damage;
        }
    }
    if (current > 0 && most <= current * 1.25f)
        return aCurrent;
    return best ? best->player : ActorLife{};
}
} // namespace Coop
