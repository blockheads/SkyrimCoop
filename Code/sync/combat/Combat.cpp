#include <Messages/FightMessages.h>
#include <Messages/PairMessages.h>
#include <algorithm>
#include <combat/Combat.h>
#include <combat/rules/Groups.h>
#include <combat/rules/Hits.h>
#include <combat/rules/Target.h>
#include <core/Lookup.h>

namespace Coop
{
bool CombatCallbacks::RideTogether(CombatSide aFirst, CombatSide aSecond, uint32_t aFirstMount, uint32_t aSecondMount)
{
    return FellowRiders(aFirst, aSecond, aFirstMount, aSecondMount);
}

HitRoute CombatCallbacks::Route(CombatSide aAttacker, CombatSide aVictim, bool aTogether, bool aReflection)
{
    return JudgeHit(aAttacker, aVictim, aTogether, aReflection);
}

ActorLife CombatCallbacks::Select(const Enemy& aEnemy, ActorLife aCurrent, std::span<const Candidate> aPlayers,
                                  uint64_t aNow)
{
    return ChooseTarget(aEnemy, aCurrent, aPlayers, aNow);
}

GroupStep CombatCallbacks::Group(uint64_t aWanted, uint64_t aHeld, bool aController, bool aShared, bool aTarget,
                                 bool aActive)
{
    return MatchGroup(aWanted, aHeld, aController, aShared, aTarget, aActive);
}

namespace
{
const ActorRecord* Living(const CopyView& aView, ActorLife aBody)
{
    const auto* row = Find(aView.actors, aBody.actor);
    return row && row->record.actor.body == aBody && !row->record.actor.state.dead ? &row->record : nullptr;
}
} // namespace

bool Combat::InCombat(const CopyView& aView, PlayerId aPlayer) const
{
    const auto concerned = [&](ActorLife aBody) {
        const auto* actor = Living(aView, aBody);
        return actor && actor->player && (aPlayer == PlayerId{} || actor->owner == aPlayer);
    };
    for (const auto& [id, fight] : m_fights)
        if (fight.state && Living(aView, fight.body) &&
            (concerned(fight.body) || std::ranges::any_of(fight.enemies, concerned)))
            return true;
    return false;
}

void Combat::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    // Kill moves own their own reward, including the ActorKill raised by their native playback.
    if (const auto* death = MessageAs<NotifyPairDeath>(aNotice))
        m_credited.emplace(death->blow.victim.actor, death->blow.victim.life);
    if (const auto* credit = MessageAs<NotifyKillCredit>(aNotice);
        credit && m_pPort && m_credited.emplace(credit->victim.actor, credit->victim.life).second)
        m_defeats.push_back({*credit});
    if (const auto* fight = MessageAs<NotifyFight>(aNotice))
    {
        if (fight->state || fight->group)
            m_fights[fight->body.actor] = *fight;
        else
            m_fights.erase(fight->body.actor);
    }
    if (const auto* hit = MessageAs<NotifyStrike>(aNotice); hit && m_pPort)
    {
        auto& last = m_received[hit->attacker.actor];
        if (hit->sequence > last)
        {
            last = hit->sequence;
            m_pending.push_back({*hit});
        }
    }
}

void Combat::Update(GameLoop, const CopyView& aView, uint64_t aNow)
{
    if (!m_pPort)
        return;
    for (auto hit : m_input->strikes.Drain())
    {
        const auto* victim = Living(aView, hit.victim);
        if (!m_session.AcceptingInput() || hit.attacker != aView.local || !victim || victim->owner == aView.here)
            continue;
        hit.sequence = ++m_sequence;
        m_session.Send(MessageFrom<RequestStrike>(hit));
        if (!victim->player)
            m_health = Meter{hit.victim, victim->actor.state.health.current, aNow + 1500};
    }
    // Credit requires the host's actual ActorKill event. An apparent lethal hit
    // is not evidence (essential actors and queued deaths).
    for (const auto& kill : m_input->kills.Drain())
    {
        const auto* killer = Find(aView.actors, kill.killer.actor);
        const auto* victim = Find(aView.actors, kill.victim.actor);
        if (aView.here == aView.host && killer && victim && killer->record.player && !victim->record.player &&
            killer->record.actor.body == kill.killer && victim->record.actor.body == kill.victim &&
            m_credited.emplace(kill.victim.actor, kill.victim.life).second)
            HostOutput(m_session).Broadcast(MessageFrom<NotifyKillCredit>(kill), aView.here);
    }
    RefreshEnemies(aView, aNow);
}

void Combat::RefreshEnemies(const CopyView& aView, uint64_t aNow)
{
    if (aView.host != aView.here)
        return;
    std::erase_if(m_enemies, [&](const auto& aRow) { return !Living(aView, aRow.second.npc); });
    for (const auto& hit : m_input->injuries.Drain())
    {
        const auto* player = Living(aView, hit.attacker);
        if (!Living(aView, hit.victim) || !player || !player->player)
            continue;
        auto& enemy = m_enemies[hit.victim.actor];
        enemy.npc = hit.victim;
        Hurt(enemy, hit.attacker, hit.damage, aNow);
    }
    for (auto& [id, enemy] : m_enemies)
    {
        enemy.hostile = false;
        std::erase_if(enemy.injuries,
                      [&](const Harm& aHit) { return aNow - aHit.tick >= 30000 || !Living(aView, aHit.player); });
    }
    for (const auto& [id, fight] : m_fights)
    {
        const auto* actor = Living(aView, fight.body);
        if (!actor || actor->player || !fight.state)
            continue;
        for (const auto target : fight.enemies)
            if (const auto* player = Living(aView, target); player && player->player)
            {
                auto& enemy = m_enemies[id];
                enemy.npc = fight.body;
                enemy.hostile = true;
                break;
            }
    }
    std::erase_if(m_enemies, [](const auto& aRow) { return !aRow.second.hostile && aRow.second.injuries.empty(); });
}

void Combat::Deliver(const CopyView& aView, uint64_t aNow)
{
    std::erase_if(m_pending, [&](Pending& aDelivery) {
        const auto& hit = aDelivery.hit;
        const auto* victim = Living(aView, hit.victim);
        if (!victim || victim->owner != aView.here || !Living(aView, hit.attacker))
            return true;
        if (!aDelivery.until)
            aDelivery.until = aNow + 1000;
        if (aNow >= aDelivery.until)
            return true;
        const auto key = std::pair{hit.victim.actor, hit.attacker.actor};
        const auto* previous = Find(m_friendly, key);
        auto hits = previous ? *previous : FriendlyHits{};
        const bool react = !victim->player && hit.damage > 0 && Retaliate(hits, aNow, m_pPort->Tolerance(hit));
        if (!m_pPort->Apply(hit, react))
            return false;
        if (hits.count)
            m_friendly[key] = hits;
        return true;
    });
    std::erase_if(m_friendly, [&](const auto& aRow) { return aNow - aRow.second.last > 30000; });
}

void Combat::Capture(const CopyView& aView, uint64_t aNow)
{
    if (aNow < m_next)
        return;
    m_next = aNow + 100;
    std::erase_if(m_seen, [&](const auto& aRow) { return !Living(aView, aRow.second.body); });
    for (const auto& [id, row] : aView.actors)
    {
        const auto& record = row.record;
        if (record.owner != aView.here)
        {
            if (row.binding)
            {
                const auto* fight = Find(m_fights, id);
                Fight show = !record.actor.state.dead && fight && fight->body == record.actor.body
                                 ? *fight
                                 : Fight{record.actor.body};
                if (record.player && show.state && !show.group)
                {
                    // 41238 can flag a player with no group. Mirror the NPCs targeting that
                    // player without turning another player's mirrored group into an enemy.
                    show.group = UINT32_MAX;
                    for (const auto& [other, battle] : m_fights)
                    {
                        const auto* foe = Living(aView, battle.body);
                        if (foe && !foe->player && std::ranges::find(battle.enemies, show.body) != battle.enemies.end())
                            show.enemies.push_back(battle.body);
                    }
                }
                m_pPort->Present(record.owner, show);
            }
            continue;
        }
        if (record.actor.state.dead)
            continue;
        const auto fight = m_pPort->Observe(record.actor.body);
        if (!fight)
            continue;
        if (const auto* seen = Find(m_seen, id); seen ? *seen == *fight : !fight->state && !fight->group)
            continue;
        m_seen[id] = *fight;
        m_session.Send(MessageFrom<RequestFight>(*fight));
    }
}

void Combat::BetweenFrames(GameLoop, const CopyView& aView, std::span<const ActorSource> aSources, uint64_t aNow)
{
    if (!m_pPort || !m_session.AcceptingInput())
        return;
    m_pPort->Publish(m_input, aView, aSources, m_enemies, aNow);
    Deliver(aView, aNow);
    std::erase_if(m_defeats, [&](Defeat& aDeath) {
        const auto& kill = aDeath.credit;
        const auto* victim = Find(aView.actors, kill.victim.actor);
        if (!victim || victim->record.actor.body != kill.victim || victim->record.player ||
            victim->record.owner == aView.here)
            return true;
        if (!victim->record.actor.state.dead || !victim->binding || victim->binding->body != kill.victim)
            return false;
        // The attacker's own game pays its statistics separately, as for a paired kill.
        const bool reward = kill.killer == aView.local;
        if (!aDeath.submitted)
            aDeath.submitted = m_pPort->Fall(*victim->binding, reward ? std::nullopt : std::optional{kill.killer});
        return aDeath.submitted && (!reward || m_pPort->Award(kill.victim));
    });
    // EnemyHealth can refuse a full-health copy. Retry once on the actual pool write.
    if (m_health)
    {
        const auto* target = Living(aView, m_health->body);
        if (!target || aNow >= m_health->until)
            m_health.reset();
        else if (!m_health->shown || target->actor.state.health.current < m_health->before)
        {
            m_pPort->ShowHealth(m_health->body);
            if (m_health->shown)
                m_health.reset();
            else
                m_health->shown = true;
        }
    }
    Capture(aView, aNow);
}

void Combat::Shutdown(GameLoop)
{
    if (m_pPort)
        m_pPort->Clear(*m_input);
    m_pPort = nullptr;
}
} // namespace Coop
