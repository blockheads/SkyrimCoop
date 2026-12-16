#include <combat/rules/Credits.h>
#include <combat/rules/Hits.h>

namespace Coop
{
namespace
{
const Representation* Combatant(const CopyView& aView, ActorLife aBody)
{
    const auto it = aView.actors.find(aBody.actor);
    return it != aView.actors.end() && it->second.record.actor.body == aBody ? &it->second : nullptr;
}
} // namespace

KillNotice JudgeKill(CombatSide aKiller, CombatSide aVictim, bool aSelf)
{
    if (!aSelf && !AttackCredit(aKiller, aVictim))
        return KillNotice::Suppress;
    const bool player = aKiller == CombatSide::Here || aKiller == CombatSide::OtherPlayer;
    return player && aVictim == CombatSide::Npc ? KillNotice::Report : KillNotice::Native;
}

bool OwesReward(const CreditedLives& aCredited, const KillCredit& aCredit)
{
    return !aCredited.contains({aCredit.victim.actor, aCredit.victim.life});
}

bool PaidByPair(const KillCredit& aPending, ActorLife aPairVictim)
{
    return aPending.victim == aPairVictim;
}

bool AcceptKill(const CopyView& aView, const KillCredit& aKill)
{
    const auto* killer = Combatant(aView, aKill.killer);
    const auto* victim = Combatant(aView, aKill.victim);
    return aView.here == aView.host && killer && victim && killer->record.player && !victim->record.player;
}

CreditStep ConfirmKill(const CopyView& aView, const CreditedLives& aCredited, const KillCredit& aKill, uint64_t aUntil,
                       uint64_t aNow)
{
    const auto* victim = Combatant(aView, aKill.victim);
    if (!victim || !OwesReward(aCredited, aKill))
        return CreditStep::Drop;
    if (victim->record.actor.state.dead)
        return CreditStep::Publish;
    return aNow < aUntil ? CreditStep::Wait : CreditStep::Expire;
}

FallPlan PlanFall(const CopyView& aView, const KillCredit& aKill, uint64_t aUntil, bool aFell, uint64_t aNow)
{
    const auto* victim = Combatant(aView, aKill.victim);
    if (!victim || victim->record.player || victim->record.owner == aView.here)
        return {FallStep::Drop};
    const auto until = aUntil ? aUntil : aNow + 5000;
    if (aNow >= until)
        return {FallStep::Expire};
    if (!victim->record.actor.state.dead || !victim->binding || victim->binding->body != aKill.victim)
        return {FallStep::Wait, until};
    // The attacker's own game pays its statistics separately, as for a paired kill.
    const bool award = aKill.killer == aView.local;
    return {aFell ? FallStep::Award : FallStep::Fall, until, award ? std::nullopt : std::optional{aKill.killer}, award};
}
} // namespace Coop
