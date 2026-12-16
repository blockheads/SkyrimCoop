#include <Messages/FightMessages.h>
#include <algorithm>
#include <combat/HostCombat.h>
#include <combat/rules/Groups.h>
#include <combat/rules/Hits.h>
#include <core/Lookup.h>
#include <utility>

namespace Coop
{
void HostCombat::Hit(PlayerId aSender, const Strike& aHit, const ActorFacts& aAttacker, const ActorFacts& aVictim,
                     ActionId aRide, ActionId aOtherRide)
{
    if (!aAttacker.player || aAttacker.owner != aSender || aAttacker.body != aHit.attacker)
        return;
    auto& last = m_last[{aHit.attacker.actor, aHit.attacker.life}];
    if (aHit.sequence <= last)
        return;
    // Even a refused strike is spent. It must not become valid after a dismount or pair release.
    const auto previous = std::exchange(last, aHit.sequence);
    if (AcceptStrike(aSender, aHit, previous, aAttacker, aVictim, aRide, aOtherRide))
        m_out.SendTo(aVictim.owner, MessageFrom<NotifyStrike>(aHit));
}

void HostCombat::Report(PlayerId aSender, const Fight& aFight, const ActorFacts& aActor,
                        std::span<const ActorFacts> aEnemies)
{
    if (!AcceptFight(aSender, aFight, aActor) || aFight.enemies.size() != aEnemies.size())
        return;
    Fight active{aFight.body, aFight.state, aFight.group};
    for (size_t i = 0; i < aEnemies.size(); ++i)
    {
        const auto& foe = aEnemies[i];
        if (foe.body != aFight.enemies[i] || !foe.alive || foe.body == aActor.body || (foe.player && aActor.player) ||
            std::ranges::find(active.enemies, foe.body) != active.enemies.end())
            continue;
        active.enemies.push_back(foe.body);
        if (aFight.target == foe.body)
            active.target = foe.body;
    }
    const auto* old = Find(m_fights, active.body.actor);
    if (old && *old == active)
        return;
    if (!active.state && !active.group)
        m_fights.erase(active.body.actor);
    else
        m_fights[active.body.actor] = active;
    m_out.Publish(MessageFrom<NotifyFight>(active));
}

void HostCombat::Retire(ActorLife aBody)
{
    m_last.erase({aBody.actor, aBody.life});
    Gone(aBody);
}

bool HostCombat::Fighting(ActorLife aPlayer) const
{
    for (const auto& [id, fight] : m_fights)
        if (fight.state && (fight.body == aPlayer || std::ranges::find(fight.enemies, aPlayer) != fight.enemies.end()))
            return true;
    return false;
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
