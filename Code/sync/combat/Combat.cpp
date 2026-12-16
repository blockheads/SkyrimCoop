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

ActorLife CombatCallbacks::Select(const Enemy& aEnemy, ActorLife aCurrent, std::span<const Candidate> aPlayers,
                                  uint64_t aNow)
{
    return ChooseTarget(aEnemy, aCurrent, aPlayers, aNow);
}

bool CombatCallbacks::HasImpact(const Strike& aHit)
{
    return Coop::HasImpact(aHit);
}

bool CombatCallbacks::BlockHealing(ActorMode aMode, bool aHeals)
{
    return Coop::BlockHealing(aMode, aHeals);
}

DamageStep CombatCallbacks::Damage(const DamageFacts& aFacts)
{
    return JudgeDamage(aFacts);
}

bool CombatCallbacks::UsesPlayerDifficulty(CombatSide aVictim)
{
    return Coop::UsesPlayerDifficulty(aVictim);
}

bool CombatCallbacks::RecordsInjury(CombatSide aAttacker, CombatSide aVictim, float aChange)
{
    return Coop::RecordsInjury(aAttacker, aVictim, aChange);
}

bool CombatCallbacks::IgnoreAttack(CombatSide aAttacker, CombatSide aVictim, bool aReacting)
{
    return Coop::IgnoreAttack(aAttacker, aVictim, aReacting);
}

HitTolerance CombatCallbacks::Tolerance(const ToleranceFacts& aFacts)
{
    return JudgeTolerance(aFacts);
}

bool CombatCallbacks::CanStrike(const StrikeTarget& aTarget)
{
    return Coop::CanStrike(aTarget);
}

bool CombatCallbacks::CanFinishStrike(const StrikeTarget& aTarget)
{
    return Coop::CanFinishStrike(aTarget);
}

KillNotice CombatCallbacks::Kill(CombatSide aKiller, CombatSide aVictim, bool aSelf)
{
    return JudgeKill(aKiller, aVictim, aSelf);
}

bool CombatCallbacks::Provoked(const Enemy* apEnemy, ActorLife aNpc, CombatSide aSide, CombatSide aOther,
                               bool aOtherDead, bool aAngered)
{
    return Coop::Provoked(apEnemy, aNpc, aSide, aOther, aOtherDead, aAngered);
}

bool CombatCallbacks::MayRetarget(const Retarget& aFacts, const Enemy* apEnemy)
{
    return Coop::MayRetarget(aFacts, apEnemy);
}

bool CombatCallbacks::NeedsSight(const Candidate& aPlayer)
{
    return Coop::NeedsSight(aPlayer);
}

bool CombatCallbacks::BlockCombat(ActorMode aMode, bool aPresenting)
{
    return Coop::BlockCombat(aMode, aPresenting);
}

bool CombatCallbacks::HoldGroup(size_t aMembers, size_t aCopies)
{
    return Coop::HoldGroup(aMembers, aCopies);
}

CombatStep CombatCallbacks::Update(ActorMode aMode, bool aSearches)
{
    return DecideCombatUpdate(aMode, aSearches);
}

bool CombatCallbacks::RestoreStopped(CombatSide aSide)
{
    return Coop::RestoreStopped(aSide);
}

AttackQuery CombatCallbacks::Attack(CombatSide aOther, uint8_t aFlags, bool aPresenting, bool aProvoked)
{
    return JudgeAttack(aOther, aFlags, aPresenting, aProvoked);
}

ActorLife CombatCallbacks::OpeningTarget(const Fight& aFight, std::span<const ActorLife> aPresent)
{
    return Coop::OpeningTarget(aFight, aPresent);
}

ActorLife CombatCallbacks::GroupToJoin(SubjectId aActor, uint64_t aWanted, std::span<const GroupHolder> aHolders)
{
    return Coop::GroupToJoin(aActor, aWanted, aHolders);
}

GroupWork CombatCallbacks::AfterGroup(bool aGroup)
{
    return Coop::AfterGroup(aGroup);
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
        std::erase_if(m_defeats, [&](const Defeat& aDeath) { return PaidByPair(aDeath.credit, victim); });
    }
    if (const auto* credit = MessageAs<NotifyKillCredit>(aNotice);
        credit && m_pPort && OwesReward(m_credited, *credit))
    {
        m_credited.emplace(credit->victim.actor, credit->victim.life);
        m_defeats.push_back({*credit});
    }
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
        const auto relay = RelayStrike(aView, hit, m_session.AcceptingInput(), aNow);
        if (!relay.send)
            continue;
        hit.sequence = ++m_sequence;
        m_session.Send(MessageFrom<RequestStrike>(hit));
        if (relay.meter)
            m_health = relay.meter;
    }
    // Credit requires the host's actual ActorKill event. An apparent lethal hit
    // is not evidence (essential actors and queued deaths).
    for (const auto& kill : m_input->kills.Drain())
        if (AcceptKill(aView, kill))
            m_unconfirmed.push_back({kill, aNow + 5000});
    // ActorKill can precede the pair's final blow. HostDeaths publishes the
    // pair decision before the dead record in the same serial batch.
    std::erase_if(m_unconfirmed, [&](const Defeat& aDeath) {
        const auto& kill = aDeath.credit;
        switch (ConfirmKill(aView, m_credited, kill, aDeath.until, aNow))
        {
        case CreditStep::Wait:
            return false;
        case CreditStep::Drop:
            return true;
        case CreditStep::Expire:
            ++m_losses.credits;
            return true;
        case CreditStep::Publish:
            m_credited.insert({kill.victim.actor, kill.victim.life});
            HostOutput(m_session).Broadcast(MessageFrom<NotifyKillCredit>(kill), aView.here);
            return true;
        }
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
    std::erase_if(m_pardoned,
                  [&](const auto& aRow) { return !KeepPardon(aView, aRow.second, Find(m_fights, aRow.first)); });
    std::erase_if(m_enemies, [&](const auto& aRow) { return !LivingCombatant(aView, aRow.second.npc); });
    for (const auto& hit : m_input->injuries.Drain())
    {
        if (!CountsInjury(aView, hit))
            continue;
        m_pardoned.erase(hit.victim.actor);
        auto& enemy = m_enemies[hit.victim.actor];
        enemy.npc = hit.victim;
        Hurt(enemy, hit.attacker, hit.damage, aNow);
    }
    for (const auto& [id, fight] : m_fights)
        if (!m_enemies.contains(id) && BecomesEnemy(aView, fight, m_pardoned.contains(id)))
            m_enemies.emplace(id, Enemy{fight.body});
    for (auto& [id, enemy] : m_enemies)
        enemy = RefreshEnemy(aView, enemy, Find(m_fights, id), aNow);
    std::erase_if(m_enemies, [](const auto& aRow) { return ForgetEnemy(aRow.second); });
}

void Combat::Spell(GameLoop, ActorLife aCaster, ActorLife aVictim, uint64_t aNow)
{
    // AddTarget already ran the spell. Only Actor's hostile reaction remains (38786).
    if (m_pPort)
        static_cast<void>(Apply({aCaster, aVictim}, aNow, true));
}

HitResult Combat::Apply(const Strike& hit, uint64_t aNow, bool aProvoke)
{
    const auto key =
        std::pair{LifeKey{hit.victim.actor, hit.victim.life}, LifeKey{hit.attacker.actor, hit.attacker.life}};
    const auto* previous = Find(m_friendly, key);
    auto hits = previous ? *previous : FriendlyHits{};
    const auto reaction = aProvoke ? React(hits, aNow, m_pPort->Tolerance(hit)) : HitReaction::None;
    const auto result = m_pPort->Apply(hit, reaction);
    switch (RecordReaction(result, reaction, hits))
    {
    case ReactionRecord::Keep:
        break;
    case ReactionRecord::Count:
        m_friendly[key] = hits;
        break;
    case ReactionRecord::Anger:
        m_pardoned.erase(hit.victim.actor);
        m_enemies[hit.victim.actor] = AngerEnemy(Find(m_enemies, hit.victim.actor), hit, aNow);
        m_friendly.erase(key);
        break;
    }
    return result;
}

void Combat::Deliver(const CopyView& aView, uint64_t aNow)
{
    std::set<SubjectId> waiting;
    std::erase_if(m_pending, [&](Pending& aDelivery) {
        const auto& hit = aDelivery.hit;
        const auto plan = PlanDelivery(aView, hit, aDelivery.until, waiting.contains(hit.victim.actor), aNow);
        aDelivery.until = plan.until;
        switch (plan.step)
        {
        case DeliveryStep::Drop:
            return true;
        case DeliveryStep::Expire:
            ++m_losses.strikes;
            return true;
        case DeliveryStep::Wait:
            return false;
        case DeliveryStep::Apply:
            break;
        }
        if (Apply(hit, aNow, plan.provoke) != HitResult::Unavailable)
            return true;
        waiting.insert(hit.victim.actor);
        return false;
    });
    std::erase_if(m_friendly, [&](const auto& aRow) { return ForgetHits(aRow.second, aNow); });
}

void Combat::Present(const CopyView& aView, uint64_t aNow)
{
    for (const auto body : m_input->stopped.Drain())
        if (LivingCombatant(aView, body))
            m_changed.insert(body.actor);

    std::erase_if(m_display, [&](const auto& aRow) {
        const auto* row = Find(aView.actors, aRow.first);
        if (row && ShowsFight(*row, aView.here))
            return false;
        m_changed.insert(aRow.first);
        return true;
    });
    for (const auto& [id, row] : aView.actors)
    {
        if (!ShowsFight(row, aView.here))
            continue;
        auto& display = m_display[id];
        if (row.binding && DisplayChanged(display, row))
        {
            display = {*row.binding, 0, row.record.actor.state.dead, row.ready};
            m_changed.insert(id);
        }
    }
    FightGroups groups;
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
        const auto plan =
            PlanDisplay(display.until, RefreshFight(record, Find(m_fights, id), m_changed, groups), aNow);
        display.until = plan.until;
        if (plan.expired)
            ++m_losses.groups;
        if (plan.present && m_pPort->Present(record.owner, CopyFight(aView, m_fights, record)))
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
        if (!SamplesFight(record, aView.here))
            continue;
        const auto fight = m_pPort->Observe(record.actor.body);
        if (!fight || !ReportsFight(Find(m_seen, id), *fight))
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
        auto plan = PlanFall(aView, aDeath.credit, aDeath.until, aDeath.submitted, aNow);
        aDeath.until = plan.until;
        if (plan.step == FallStep::Fall)
        {
            aDeath.submitted = m_pPort->Fall(*aView.actors.at(aDeath.credit.victim.actor).binding, plan.killer);
            plan = PlanFall(aView, aDeath.credit, aDeath.until, aDeath.submitted, aNow);
        }
        switch (plan.step)
        {
        case FallStep::Wait:
        case FallStep::Fall:
            return false;
        case FallStep::Drop:
            return true;
        case FallStep::Expire:
            ++m_losses.credits;
            return true;
        case FallStep::Award:
            return !plan.award || m_pPort->Award(aDeath.credit.victim);
        }
        return true;
    });
    if (m_health)
        switch (StepMeter(aView, *m_health, aNow))
        {
        case MeterStep::Wait:
            break;
        case MeterStep::Drop:
            m_health.reset();
            break;
        case MeterStep::Show:
            m_pPort->ShowHealth(m_health->body);
            m_health->shown = true;
            break;
        case MeterStep::ShowLast:
            m_pPort->ShowHealth(m_health->body);
            m_health.reset();
            break;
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
