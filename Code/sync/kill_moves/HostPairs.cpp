#include <Messages/PairMessages.h>
#include <core/Lookup.h>
#include <kill_moves/HostPairs.h>
#include <kill_moves/KillMoves.h>
#include <kill_moves/rules/Death.h>
#include <kill_moves/rules/Selection.h>

namespace Coop
{
void HostPairs::Select(PlayerId aSender, const Attack& aAttack, const ActorFacts& aAttacker, const ActorFacts& aVictim)
{
    if (aSender != aAttacker.owner || aAttack.attacker != aAttacker.body)
        return;
    auto& last = m_swings[{aAttack.attacker.actor, aAttack.attacker.life}];
    if (aAttack.swing <= last)
        return;
    const auto previous = std::exchange(last, aAttack.swing);
    Pair pair{{}, aSender, aAttack};
    if (CanGrant(aSender, aAttack, previous, aAttacker, aVictim) &&
        (!m_pLocal || (m_pLocal->Eligible(aAttacker) && m_pLocal->Eligible(aVictim))))
    {
        pair.id = m_out.NewAction();
        if (m_roles.Start(aAttacker, Role::Attacker, aVictim, Role::Victim, pair.id))
        {
            m_pairs.emplace(pair.id, Held{pair});
            if (m_pLocal)
                m_pLocal->Hold(pair);
            return m_out.Broadcast(MessageFrom<NotifyPair>(pair));
        }
    }
    pair.phase = PairPhase::Retired;
    m_out.SendTo(aSender, MessageFrom<NotifyPair>(pair));
}

void HostPairs::Release(Pair& aPair)
{
    aPair.phase = PairPhase::Retired;
    if (m_pLocal)
        m_pLocal->Withdraw(aPair.id);
    m_roles.Release(aPair.attack.attacker, aPair.id);
    m_roles.Release(aPair.attack.victim, aPair.id);
    m_out.Broadcast(MessageFrom<NotifyPair>(aPair));
    m_pairs.erase(aPair.id);
}

std::optional<ActorLife> HostPairs::Step(PlayerId aSender, const PairStep& aStep, const ActorFacts& aAttacker,
                                         const ActorFacts& aVictim)
{
    auto* held = Find(m_pairs, aStep.pair);
    if (!held)
        return {};
    auto& pair = held->pair;
    switch (DecidePairStep(aSender, pair, aStep, aAttacker, aVictim))
    {
    case StepResult::Ignore:
        return {};
    case StepResult::Release:
    {
        const bool reconcile = held->confirmed && aVictim.alive;
        Release(pair);
        if (reconcile)
            return aVictim.body;
        return {};
    }
    case StepResult::Play:
        pair.layout = aStep.layout;
        break;
    case StepResult::Finish:
        break;
    }
    pair.phase = aStep.phase;
    m_out.Broadcast(MessageFrom<NotifyPair>(pair));
    return {};
}

bool HostPairs::Confirm(PlayerId aSender, const ActorFacts& aVictim)
{
    if (!aVictim.use || aVictim.use->role != Role::Victim || aSender != aVictim.owner)
        return false;
    auto* held = Find(m_pairs, aVictim.use->action);
    if (!held || held->pair.attack.victim != aVictim.body)
        return false;
    held->confirmed = true;
    return true;
}

std::optional<Fatality> HostPairs::Finish(PlayerId aSender, const Blow& aBlow, const ActorFacts& aAttacker,
                                          const ActorFacts& aVictim)
{
    const auto* held = Find(m_pairs, aBlow.pair);
    if (!held)
        return {};
    return AcceptBlow(aSender, held->pair, aAttacker, aVictim, aBlow);
}

std::optional<ActorLife> HostPairs::Gone(ActorLife aBody)
{
    const auto use = m_roles.Use(aBody);
    if (!use)
        return {};
    auto* held = Find(m_pairs, use->action);
    if (!held)
        return {};
    std::optional<ActorLife> death;
    if (held->confirmed && aBody == held->pair.attack.attacker)
        death = held->pair.attack.victim;
    Release(held->pair);
    return death;
}

void HostPairs::WriteSnapshot(PlayerId aPlayer)
{
    for (const auto& [id, held] : m_pairs)
        m_out.SendTo(aPlayer, MessageFrom<NotifyPair>(held.pair));
}
} // namespace Coop
