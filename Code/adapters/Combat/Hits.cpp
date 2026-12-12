#include <Actor.h>
#include <Combat/HitData.h>
#include <Forms/ActorValueInfo.h>
#include <Functions/Pairs.h>
#include <References.h>
#include <ScopedSet.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Combat/Fighting.h>
#include <cmath>

namespace Coop::Native
{
namespace
{
// ProcessHit can queue itself. Only the invocation actually reaching 37335 or
// 37710 produces a strike. A nested hit gets its own frame.
struct ImpactFrame
{
    Actor* victim{};
    Actor* hitter{};
    HitRoute route{};
    Strike hit;

    bool Matches(Actor* apVictim, Actor* apHitter) const
    {
        return victim == apVictim && hitter == apHitter;
    }
};
thread_local ImpactFrame* s_impact{};
thread_local bool s_friendly{};
thread_local Actor* s_swing{};
thread_local Actor* s_reacting{};
} // namespace

HitRoute Fighting::View::Route(Actor* apHitter, Actor* apVictim, bool aReflection) const
{
    const auto* attacker = Find(apHitter);
    const auto* victim = Find(apVictim);
    const bool together = attacker && victim && attacker != victim &&
                          CombatCallbacks::RideTogether(attacker->side, victim->side, attacker->mount, victim->mount);
    return CombatCallbacks::Route(attacker ? attacker->side : CombatSide::World,
                                  victim ? victim->side : CombatSide::Npc, together, aReflection);
}

void Fighting::Deal(Actor* apActor, Actor* apTarget, void* apArrow, bool aLeft,
                    Engine::SignatureOf<38627>* apReal) const
{
    const auto view = m_jobs.Read();
    if (!view || !view->input)
        return apReal(apActor, apTarget, apArrow, aLeft);
    const auto* source = view->Find(apActor);
    const auto* target = view->Find(apTarget);
    if ((source && source->Player() && !m_canAct()) || Together(apActor, apTarget))
        return;
    const ScopedSet swing(s_swing, apActor);
    const ScopedSet guard(s_friendly, source && target && source != target && source->Player() && target->Player());
    apReal(apActor, apTarget, apArrow, aLeft);
}

uint64_t Fighting::Process(TESObjectREFR* apTarget, HitData* apHit, Engine::SignatureOf<38586>* apReal) const
{
    const auto view = m_jobs.Read();
    if (!view || !view->input || !apHit || !apTarget || apTarget->formType != Actor::Type)
        return apReal(apTarget, apHit);
    auto* victim = static_cast<Actor*>(apTarget);
    const Reference source(apHit->aggressor);
    auto* attacker = source.Get();
    const auto* from = view->Find(attacker);
    const auto* to = view->Find(victim);
    const bool players = from && to && from != to && from->Player() && to->Player();
    if ((from && from->Player() && !m_canAct()) || Together(attacker, victim))
        return 0;
    ImpactFrame frame{victim, attacker, view->Route(attacker, victim)};
    // A replayed swing must still raise TESHitEvent on the host NPC (Vilkas).
    // Suppress its damage, stagger and retaliation at their individual calls.
    if (frame.route == HitRoute::Ignore &&
        !(from && from->side == CombatSide::OtherPlayer && to && to->side == CombatSide::Npc))
        return 0;
    if (frame.route == HitRoute::Relay)
        frame.hit = {from->life, to->life};
    const ScopedSet scope(s_impact, &frame);
    const ScopedSet friendly(s_friendly, players);
    const auto result = apReal(apTarget, apHit);
    if (frame.route == HitRoute::Relay && (frame.hit.damage > 0 || frame.hit.stagger > 0) && m_canAct())
        view->input->Landed(frame.hit);
    return result;
}

bool Fighting::Damage(Actor* apVictim, float aDamage, Actor* apHitter, bool aRaw,
                      Engine::SignatureOf<37335>* apReal) const
{
    const auto view = m_jobs.Read();
    if (view && view->input && m_protected(apVictim))
        return false;
    const bool reflected = !s_impact && s_swing && s_swing == apVictim;
    const auto route = view ? view->Route(apHitter, apVictim, reflected) : HitRoute::Native;
    if (route == HitRoute::Native)
    {
        if (m_copies.Mode(apVictim) != ActorMode::Local)
            return false;
        return apReal(apVictim, aDamage, apHitter, aRaw);
    }
    if (route != HitRoute::Relay || !m_canAct() || apVictim->IsHeldByKillMove())
        return false;
    // 26503 selects the incoming multiplier by comparing its argument to
    // g_thePlayer. The remote player's native body here is a Character.
    const auto* difficultyTarget = view->Find(apVictim)->Player() ? PlayerCharacter::Get() : apVictim;
    const auto damage = GameplayFormulas::CalculateRealDamage(difficultyTarget, aDamage, aRaw);
    if (!std::isfinite(damage) || damage <= 0)
        return false;
    if (s_impact && s_impact->Matches(apVictim, apHitter))
        s_impact->hit.damage += damage;
    else
        view->input->Landed({view->Find(apHitter)->life, view->Find(apVictim)->life, damage});
    return apVictim->GetActorValue(ActorValueInfo::kHealth) <= damage;
}

bool Fighting::Stagger(Actor* apVictim, float aMagnitude, Actor* apHitter) const
{
    if (!s_impact || !s_impact->Matches(apVictim, apHitter) || s_impact->route == HitRoute::Native)
        return false;
    if (s_impact->route == HitRoute::Relay && m_canAct() && std::isfinite(aMagnitude) && aMagnitude > 0)
        s_impact->hit.stagger = aMagnitude;
    return true;
}

void Fighting::Health(Actor* apVictim, Actor* apHitter, float aDelta) const
{
    if (!apHitter || aDelta >= 0 || !m_canAct())
        return;
    const auto view = m_jobs.Read();
    const auto* victim = view ? view->Find(apVictim) : nullptr;
    const auto* player = view ? view->Find(apHitter) : nullptr;
    if (victim && victim->side == CombatSide::Npc && player && player->Player())
        view->input->LostHealth(victim->life, player->life, -aDelta);
}

bool Fighting::IgnoreSkill()
{
    return s_friendly;
}

bool Fighting::IgnoreAttack(Actor* apVictim, Actor* apHitter) const
{
    if (s_reacting == apVictim)
        return false;
    const auto view = m_jobs.Read();
    const auto* from = view ? view->Find(apHitter) : nullptr;
    const auto* to = view ? view->Find(apVictim) : nullptr;
    return (from && from->side == CombatSide::OtherPlayer) ||
           (to && (to->side == CombatSide::OtherPlayer || to->side == CombatSide::NpcCopy));
}

int32_t Fighting::Tolerance(const Strike& aHit) const
{
    const auto view = m_jobs.Read();
    if (!view)
        return 0;
    const auto victim = view->Resolve(aHit.victim);
    const auto hitter = view->Resolve(aHit.attacker);
    if (!victim.Get() || !hitter.Get())
        return 0;
    const auto relation = victim.Get()->GetFactionReaction(hitter.Get());
    if (relation != 2 && relation != 3)
        return 0;
    if (victim.Get()->formFlags & 0x100000)
        return 1000;
    const bool combat = victim.Get()->pCombatController != nullptr;
    const VersionDbPtr<int32_t> allowed(relation == 3 ? (combat ? 370670 : 370673) : (combat ? 370676 : 370679));
    const auto* value = allowed.Get();
    return value ? *value : 0;
}

bool Fighting::Apply(const Strike& aHit, bool aRetaliate)
{
    const auto view = m_jobs.Read();
    if (!view || !m_canAct())
        return false;
    const auto target = view->Resolve(aHit.victim);
    const auto hitter = view->Resolve(aHit.attacker);
    auto* victim = target.Get();
    auto* attacker = hitter.Get();
    if (!victim || !attacker)
        return false;
    if (m_protected(victim) || victim->IsHeldByKillMove() || victim->IsDead() || Together(attacker, victim) ||
        m_copies.Mode(victim) != ActorMode::Local)
        return true;
    if (aHit.damage > 0)
        victim->DamageHealth(aHit.damage, attacker);
    if (victim->IsDead() || victim->IsDeleted() || m_jobs.Read() != view)
        return true;
    if (aRetaliate)
    {
        const ScopedSet reactive(s_reacting, victim);
        ENGINE_FUNCTION(aggression, 37671);
        ENGINE_FUNCTION(attacked, 38626);
        attacked(victim, attacker, 0, aggression(victim));
    }
    if (aHit.stagger > 0 && !victim->IsDead() && m_jobs.Read() == view)
    {
        ENGINE_FUNCTION(stagger, 37710);
        stagger(victim, aHit.stagger, attacker);
    }
    return true;
}

void Fighting::Killed(const ActorKillCredit* apEvent) const
{
    if (!apEvent || !m_canAct())
        return;
    const auto view = m_jobs.Read();
    const auto* source = view ? view->Find(apEvent->killer) : nullptr;
    const auto* victim = view ? view->Find(apEvent->victim) : nullptr;
    if (source && source->Player() && victim && victim->side == CombatSide::Npc)
        view->input->Killed({source->life, victim->life});
}

bool Fighting::Fall(const ActorKey& aCopy, std::optional<ActorLife> aKiller)
{
    if (!m_canAct() || !m_jobs.Read())
        return false;
    const auto ref = m_copies.Resolve(aCopy);
    if (!ref.Get() || m_protected(ref.Get()))
        return false;
    return ref.Get()->IsDead() || m_die(aCopy, aKiller);
}

bool Fighting::Award(ActorLife aVictim)
{
    const auto view = m_jobs.Read();
    if (!view || !m_canAct())
        return false;
    const auto ref = view->Resolve(aVictim);
    auto* victim = ref.Get();
    auto* player = PlayerCharacter::Get();
    if (!victim || !victim->IsDead() || !player)
        return false;
    POINTER_SKYRIMSE(ActorKillStats, stats, 381142);
    ENGINE_FUNCTION(source, 38338);
    ENGINE_FUNCTION(record, 37011);
    const ActorKillCredit event{player, victim};
    record(stats.Get(), &event, source());
    return true;
}

void Fighting::ShowHealth(ActorLife aActor)
{
    const auto view = m_jobs.Read();
    if (!view || !m_canAct())
        return;
    const auto ref = view->Resolve(aActor);
    if (auto* actor = ref.Get())
    {
        const auto handle = actor->GetHandle();
        ENGINE_FUNCTION(show, 52844);
        show(&handle);
    }
}

bool Fighting::Hostile(Actor* apActor, Actor* apOther) const
{
    const auto view = m_jobs.Read();
    if (!view || (view->opponents.empty() && !s_reacting))
        return false;
    const auto* actor = view->Find(apActor);
    const auto* other = view->Find(apOther);
    if (!actor || actor->side != CombatSide::Npc || !other || !other->Player() || other->dead || !m_canAct())
        return false;
    const auto it = view->opponents.find(actor->life.actor);
    return s_reacting == apActor ||
           (it != view->opponents.end() && it->second.npc == actor->life && it->second.hostile);
}
} // namespace Coop::Native
