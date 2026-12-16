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
    const std::pair life{aAttack.attacker.actor, aAttack.attacker.life};
    const auto* last = Find(m_swings, life);
    const auto previous = last ? *last : 0;
    if (!CountsSwing(aSender, aAttack, aAttacker, previous))
        return;
    m_swings[life] = aAttack.swing;
    Pair pair{{}, aSender, aAttack};
    if (CanGrant(aSender, aAttack, previous, aAttacker, aVictim) &&
        m_local.Eligible(aAttacker) && m_local.Eligible(aVictim))
    {
        pair.id = m_out.NewAction();
        if (m_roles.Start(aAttacker, Role::Attacker, aVictim, Role::Victim, pair.id))
        {
            m_pairs.emplace(pair.id, Held{pair});
            m_local.Hold(pair);
            return m_out.Broadcast(MessageFrom<NotifyPair>(pair));
        }
    }
    pair.phase = PairPhase::Retired;
    m_out.SendTo(aSender, MessageFrom<NotifyPair>(pair));
}

void HostPairs::Release(Pair& aPair)
{
    aPair.phase = PairPhase::Retired;
    m_local.Withdraw(aPair.id);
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
        const bool owed = OwesDeath(held->confirmed, aVictim);
        Release(pair);
        if (owed)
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
    auto* held = aVictim.use ? Find(m_pairs, aVictim.use->action) : nullptr;
    if (!held || !ConfirmsDeath(aSender, held->pair, aVictim))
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
    const auto death = DeathAfterLeaving(held->pair, held->confirmed, aBody);
    Release(held->pair);
    return death;
}

void HostPairs::WriteSnapshot(PlayerId aPlayer)
{
    for (const auto& [id, held] : m_pairs)
        m_out.SendTo(aPlayer, MessageFrom<NotifyPair>(held.pair));
}
} // namespace Coop
