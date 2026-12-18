#include <Messages/CopyMessages.h>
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

bool CombatCallbacks::AttackCredit(CombatSide aAttacker, CombatSide aVictim)
{
    return Coop::AttackCredit(aAttacker, aVictim);
}

bool CombatCallbacks::PlayerFinisher(CombatSide aAttacker, CombatSide aVictim, bool aDead)
{
    return Coop::PlayerFinisher(aAttacker, aVictim, aDead);
}

HitRoute CombatCallbacks::Route(CombatSide aAttacker, CombatSide aVictim, bool aTogether, bool aReflection)
{
    return JudgeHit(aAttacker, aVictim, aTogether, aReflection);
}

ActorLife CombatCallbacks::Select(const Enemy& aEnemy, ActorLife aCurrent, ActorLife aSkyrim,
                                  std::span<const Candidate> aPlayers, uint64_t aNow)
{
    return ChooseTarget(aEnemy, aCurrent, aSkyrim, aPlayers, aNow);
}

GroupStep CombatCallbacks::Group(uint64_t aWanted, uint64_t aHeld, bool aController, bool aShared, bool aTarget,
                                 bool aActive)
{
    return MatchGroup(aWanted, aHeld, aController, aShared, aTarget, aActive);
}

bool Combat::InCombat(const CopyView& aView, PlayerId aPlayer) const
{
    return FightingNow(aView, m_fights, aPlayer);
}

void Combat::OnNotice(GameLoop, const NotifyMessage& aNotice)
{
    if (const auto* body = MessageAs<NotifyRetireActor>(aNotice))
    {
        m_received.erase({body->actor, body->life});
        m_credited.erase({body->actor, body->life});
    }
    // Kill moves own their own reward, including the ActorKill raised by their native playback.
    if (const auto* death = MessageAs<NotifyPairDeath>(aNotice))
    {
        const auto victim = death->blow.victim;
        m_credited.emplace(victim.actor, victim.life);
        std::erase_if(m_defeats, [&](const Defeat& aDeath) { return aDeath.credit.victim == victim; });
    }
    if (const auto* credit = MessageAs<NotifyKillCredit>(aNotice);
        credit && m_pPort && m_credited.emplace(credit->victim.actor, credit->victim.life).second)
        m_defeats.push_back({*credit});
    if (const auto* fight = MessageAs<NotifyFight>(aNotice))
    {
        m_changed.insert(fight->body.actor);
        if (fight->state || fight->group)
            m_fights[fight->body.actor] = *fight;
        else
            m_fights.erase(fight->body.actor);
    }
    if (const auto* hit = MessageAs<NotifyStrike>(aNotice); hit && m_pPort)
    {
        auto& last = m_received[{hit->attacker.actor, hit->attacker.life}];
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
        const auto* victim = LivingCombatant(aView, hit.victim);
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
            killer->record.actor.body == kill.killer && victim->record.actor.body == kill.victim)
            m_unconfirmed.push_back({kill, aNow + 5000});
    }
    // ActorKill can precede the pair's final blow. HostDeaths publishes the
    // pair decision before the dead record in the same serial batch.
    std::erase_if(m_unconfirmed, [&](const Defeat& aDeath) {
        const auto& kill = aDeath.credit;
        const LifeKey key{kill.victim.actor, kill.victim.life};
        const auto* victim = Find(aView.actors, kill.victim.actor);
        if (!victim || victim->record.actor.body != kill.victim || m_credited.contains(key))
            return true;
        if (!victim->record.actor.state.dead)
        {
            if (aNow < aDeath.until)
                return false;
            ++m_losses.credits;
            return true;
        }
        m_credited.insert(key);
        HostOutput(m_session).Broadcast(MessageFrom<NotifyKillCredit>(kill), aView.here);
        return true;
    });
    RefreshEnemies(aView, aNow);
}

void Combat::Pardoned(GameLoop, std::span<const ActorLife> aFighters)
{
    for (const auto fighter : aFighters)
    {
        m_enemies.erase(fighter.actor);
        m_pardoned[fighter.actor] = fighter;
    }
}

void Combat::RefreshEnemies(const CopyView& aView, uint64_t aNow)
{
    if (aView.host != aView.here)
        return;
    // Skyrim takes time to leave combat after 41340. Do not give the paid guard its target back.
    std::erase_if(m_pardoned, [&](const auto& aRow) {
        const auto* fight = Find(m_fights, aRow.first);
        return !fight || fight->body != aRow.second || !fight->state || !LivingCombatant(aView, aRow.second);
    });
    std::erase_if(m_enemies, [&](const auto& aRow) { return !LivingCombatant(aView, aRow.second.npc); });
    for (const auto& hit : m_input->injuries.Drain())
    {
        const auto* player = LivingCombatant(aView, hit.attacker);
        if (!LivingCombatant(aView, hit.victim) || !player || !player->player)
            continue;
        m_pardoned.erase(hit.victim.actor);
        auto& enemy = m_enemies[hit.victim.actor];
        enemy.npc = hit.victim;
        Hurt(enemy, hit.attacker, hit.damage, aNow);
    }
    for (const auto& [id, fight] : m_fights)
    {
        const auto* actor = LivingCombatant(aView, fight.body);
        if (!actor || actor->player || !fight.state || m_pardoned.contains(id) || m_enemies.contains(id))
            continue;
        for (const auto target : fight.enemies)
            if (const auto* player = LivingCombatant(aView, target); player && player->player)
            {
                m_enemies.emplace(id, Enemy{fight.body});
                break;
            }
    }
    for (auto& [id, enemy] : m_enemies)
    {
        const auto* fight = Find(m_fights, id);
        const bool active = fight && fight->body == enemy.npc && fight->state;
        const bool targetsPlayer = active && std::ranges::any_of(fight->enemies, [&](ActorLife aTarget) {
            const auto* target = LivingCombatant(aView, aTarget);
            return target && target->player;
        });
        if (targetsPlayer || !LivingCombatant(aView, enemy.angeredBy))
            enemy.angerUntil = 0;
        enemy.hostile = PursuesPlayers(enemy, active, targetsPlayer, active && fight->enemies.empty(), aNow);
        std::erase_if(enemy.injuries, [&](const Harm& aHit) {
            return !KeepInjury(aHit.tick, aNow, active) || !LivingCombatant(aView, aHit.player);
        });
    }
    std::erase_if(m_enemies, [](const auto& aRow) { return !aRow.second.hostile && aRow.second.injuries.empty(); });
}

void Combat::Spell(GameLoop, ActorLife aCaster, ActorLife aVictim, uint64_t aNow)
{
    // AddTarget already ran the spell. Only Actor's hostile reaction remains (38786).
    if (m_pPort)
        static_cast<void>(Apply({aCaster, aVictim}, aNow, true));
}

void Combat::Reached(GameLoop, const CopyView& aView, ActorLife aVictim, uint64_t aNow)
{
    const auto* victim = LivingCombatant(aView, aVictim);
    if (!victim || victim->player || victim->owner == aView.here)
        return;
    // Each landing of a held spell renews the watch. A burn goes on after the last one.
    const uint64_t until = aNow + 5000;
    if (m_health && m_health->body == aVictim)
        m_health->until = until;
    else
        m_health = Meter{aVictim, victim->actor.state.health.current, until, true};
}

HitResult Combat::Apply(const Strike& hit, uint64_t aNow, bool aProvoke)
{
    const auto key =
        std::pair{LifeKey{hit.victim.actor, hit.victim.life}, LifeKey{hit.attacker.actor, hit.attacker.life}};
    const auto* previous = Find(m_friendly, key);
    auto hits = previous ? *previous : FriendlyHits{};
    const auto reaction = aProvoke ? React(hits, aNow, m_pPort->Tolerance(hit)) : HitReaction::None;
    const auto result = m_pPort->Apply(hit, reaction);
    if (result == HitResult::Applied && reaction == HitReaction::Anger)
    {
        m_pardoned.erase(hit.victim.actor);
        auto& enemy = m_enemies[hit.victim.actor];
        enemy.npc = hit.victim;
        enemy.hostile = true;
        enemy.angeredBy = hit.attacker;
        enemy.angerUntil = aNow + 30000;
        m_friendly.erase(key);
    }
    else if (result == HitResult::Applied && hits.count)
        m_friendly[key] = hits;
    return result;
}

void Combat::Deliver(const CopyView& aView, uint64_t aNow)
{
    std::set<SubjectId> waiting;
    std::erase_if(m_pending, [&](Pending& aDelivery) {
        const auto& hit = aDelivery.hit;
        const auto* victim = LivingCombatant(aView, hit.victim);
        if (!victim || victim->owner != aView.here || !LivingCombatant(aView, hit.attacker))
            return true;
        if (!aDelivery.until)
            aDelivery.until = aNow + 1000;
        if (aNow >= aDelivery.until)
        {
            ++m_losses.strikes;
            return true;
        }
        if (waiting.contains(hit.victim.actor))
            return false;
        const auto result = Apply(hit, aNow, !victim->player && hit.damage > 0);
        if (result == HitResult::Unavailable)
        {
            waiting.insert(hit.victim.actor);
            return false;
        }
        return true;
    });
    std::erase_if(m_friendly, [&](const auto& aRow) { return aNow - aRow.second.last > 30000; });
}

void Combat::Present(const CopyView& aView, uint64_t aNow)
{
    for (const auto body : m_input->stopped.Drain())
        if (LivingCombatant(aView, body))
            m_changed.insert(body.actor);

    std::erase_if(m_display, [&](const auto& aRow) {
        const auto* row = Find(aView.actors, aRow.first);
        if (row && row->binding && row->record.owner != aView.here)
            return false;
        m_changed.insert(aRow.first);
        return true;
    });
    for (const auto& [id, row] : aView.actors)
    {
        if (!row.binding || row.record.owner == aView.here)
            continue;
        auto& display = m_display[id];
        if (display.binding != *row.binding || display.dead != row.record.actor.state.dead ||
            display.ready != row.ready)
        {
            display = {*row.binding, 0, row.record.actor.state.dead, row.ready};
            m_changed.insert(id);
        }
    }
    // A group shares its target array. A flagged player's synthetic group
    // also depends on the NPCs listing that player as an enemy.
    std::set<std::pair<PlayerId, uint32_t>> groups;
    for (const auto id : m_changed)
    {
        const auto* fight = Find(m_fights, id);
        const auto* row = Find(aView.actors, id);
        if (row && fight && fight->group)
            groups.emplace(row->record.owner, *fight->group);
    }
    for (auto& [id, display] : m_display)
    {
        const auto& record = aView.actors.at(id).record;
        const auto* fight = Find(m_fights, id);
        const bool refresh =
            m_changed.contains(id) ||
            (!m_changed.empty() && fight &&
             ((record.player && !fight->group) || (fight->group && groups.contains({record.owner, *fight->group})) ||
              std::ranges::any_of(fight->enemies, [&](ActorLife aBody) { return m_changed.contains(aBody.actor); })));
        if (!refresh && !display.until)
            continue;
        if (!display.until)
            display.until = aNow + 1000;
        if (aNow >= display.until)
        {
            ++m_losses.groups;
            display.until = 0;
        }
        else if (m_pPort->Present(record.owner, CopyFight(aView, m_fights, record)))
            display.until = 0;
    }
    m_changed.clear();
}

void Combat::Capture(const CopyView& aView, uint64_t aNow)
{
    if (aNow < m_next)
        return;
    m_next = aNow + 100;
    std::erase_if(m_seen, [&](const auto& aRow) { return !LivingCombatant(aView, aRow.second.body); });
    for (const auto& [id, row] : aView.actors)
    {
        const auto& record = row.record;
        if (record.owner != aView.here || record.actor.state.dead)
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
        if (!aDeath.until)
            aDeath.until = aNow + 5000;
        if (aNow >= aDeath.until)
        {
            ++m_losses.credits;
            return true;
        }
        if (!victim->record.actor.state.dead || !victim->binding || victim->binding->body != kill.victim)
            return false;
        // The attacker's own game pays its statistics separately, as for a paired kill.
        const bool reward = kill.killer == aView.local;
        if (!aDeath.submitted)
            aDeath.submitted = m_pPort->Fall(*victim->binding, reward ? std::nullopt : std::optional{kill.killer});
        return aDeath.submitted && (!reward || m_pPort->Award(kill.victim));
    });
    // EnemyHealth (51672) can refuse a full-health copy, so ask again as the pool falls (38492 does for its player).
    if (m_health)
    {
        const auto* target = LivingCombatant(aView, m_health->body);
        if (!target || aNow >= m_health->until)
            m_health.reset();
        else
        {
            const float health = target->actor.state.health.current;
            if (ShowsHealth(m_health->asked, m_health->before, health))
                m_pPort->ShowHealth(m_health->body);
            m_health->asked = true;
            m_health->before = health;
        }
    }
    Capture(aView, aNow);
    Present(aView, aNow);
}

void Combat::Shutdown(GameLoop)
{
    if (m_pPort)
        m_pPort->Clear(*m_input);
    m_pPort = nullptr;
}
} // namespace Coop
