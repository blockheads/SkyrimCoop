#include <Messages/FightMessages.h>
#include <combat/HostCombat.h>
#include <combat/rules/Credits.h>
#include <combat/rules/Groups.h>
#include <combat/rules/Hits.h>
#include <core/Lookup.h>

namespace Coop
{
void HostCombat::Hit(PlayerId aSender, const Strike& aHit, const ActorFacts& aAttacker, const ActorFacts& aVictim,
                     ActionId aRide, ActionId aOtherRide)
{
    const LifeKey key{aHit.attacker.actor, aHit.attacker.life};
    const auto* last = Find(m_last, key);
    const auto receipt = ReceiveStrike(aSender, aHit, last ? *last : 0, aAttacker, aVictim, aRide, aOtherRide);
    if (receipt.spend)
        m_last[key] = aHit.sequence;
    if (receipt.deliver)
        m_out.SendTo(aVictim.owner, MessageFrom<NotifyStrike>(aHit));
}

void HostCombat::Report(PlayerId aSender, const Fight& aFight, const ActorFacts& aActor,
                        std::span<const ActorFacts> aEnemies)
{
    const auto active = ResolveFight(aSender, aFight, aActor, aEnemies);
    if (!active)
        return;
    const auto* old = Find(m_fights, active->body.actor);
    if (old && *old == *active)
        return;
    if (!active->state && !active->group)
        m_fights.erase(active->body.actor);
    else
        m_fights[active->body.actor] = *active;
    m_out.Publish(MessageFrom<NotifyFight>(*active));
}

void HostCombat::Retire(ActorLife aBody)
{
    m_last.erase({aBody.actor, aBody.life});
    Gone(aBody);
}

bool HostCombat::Fighting(ActorLife aPlayer) const
{
    return InFight(m_fights, aPlayer);
}

void HostCombat::Gone(ActorLife aBody)
{
    if (const auto* fight = Find(m_fights, aBody.actor); fight && fight->body == aBody)
    {
        m_fights.erase(aBody.actor);
        m_out.Publish(MessageFrom<NotifyFight>(Fight{aBody}));
    }
    for (auto& [id, fight] : m_fights)
        if (std::erase(fight.enemies, aBody))
        {
            if (fight.target == aBody)
                fight.target = {};
            m_out.Publish(MessageFrom<NotifyFight>(fight));
        }
}

void HostCombat::WriteSnapshot(PlayerId aRecipient)
{
    for (const auto& [id, fight] : m_fights)
        m_out.SendTo(aRecipient, MessageFrom<NotifyFight>(fight));
}
} // namespace Coop
