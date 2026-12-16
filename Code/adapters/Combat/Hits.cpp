#include <Actor.h>
#include <Combat/HitData.h>
#include <Effects/ValueModifierEffect.h>
#include <Events.h>
#include <Forms/ActorValueInfo.h>
#include <Functions/Core.h>
#include <Functions/Pairs.h>
#include <References.h>
#include <ScopedSet.h>
#include <Utils.h>
#include <adapters/Actors/ActorCopies.h>
#include <adapters/Actors/Reference.h>
#include <adapters/Combat/Fighting.h>
#if COOP_TEST_HARNESS
#include <adapters/Diagnostics/Outcomes.h>
#endif
#include <cmath>

namespace Coop::Native
{
namespace
{
thread_local Actor* s_valueTarget{};

void Relay(CombatCallbacks& aInput, const Strike& aHit)
{
    aInput.Landed(aHit);
#if COOP_TEST_HARNESS
    if (const auto* observe = g_outcomeObserver.load())
        observe->strike(aHit.damage);
#endif
}

// ProcessHit can queue itself. Only the invocation producing contact, damage
// or stagger sends a strike. A nested hit gets its own frame.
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
thread_local Actor* s_anger{};

bool WithoutCredit(const Fighting::Body* apSource, const Fighting::Body* apTarget)
{
    return apSource && apTarget && apSource != apTarget &&
           !CombatCallbacks::AttackCredit(apSource->side, apTarget->side);
}

// Only the unqueued ProcessHit emits the physical event, before DoDamage.
// No native references escape this synchronous callback.
struct Contacts final : BSTEventSink<TESHitEvent>
{
    BSTEventResult OnEvent(const TESHitEvent* apEvent, const EventDispatcher<TESHitEvent>*) override
    {
        if (apEvent && s_impact && s_impact->route == HitRoute::Relay && !s_impact->hit.contact &&
            apEvent->hit == s_impact->victim && apEvent->hitter == s_impact->hitter && !apEvent->projectile)
        {
            const auto source = apEvent->source < 0xff000000 ? apEvent->source : 0u;
            s_impact->hit.contact = WeaponContact{source, static_cast<uint8_t>(apEvent->flags & 15)};
        }
        return BSTEventResult::kOk;
    }
};
Contacts s_contacts;
} // namespace

void Fighting::Listen(bool aEnable)
{
    if (m_listening == aEnable)
        return;
    if (auto* events = EventDispatcherManager::Get())
    {
        if (aEnable)
            events->hitEvent.RegisterSink(&s_contacts);
        else
            events->hitEvent.UnRegisterSink(&s_contacts);
        m_listening = aEnable;
    }
}

// KillImpl repeats this exact eligibility check after the queued kill. Keep the
// actual attacker for damage, AI, scripts and the kill event, even on that task.
Actor* Fighting::Eligibility(Actor* apVictim, Actor* apHitter) const
{
    constexpr uint32_t cProtected = 1u << 19;
    if (!Active() || !apVictim || !(apVictim->flags2 & cProtected))
        return apHitter;
    // The published body already carries the host's decision, including on a later KillImpl task.
    const auto view = Read();
    const auto* from = view ? view->Find(apHitter) : nullptr;
    const auto* to = view ? view->Find(apVictim) : nullptr;
    if (to && CombatCallbacks::PlayerFinisher(from ? from->side : CombatSide::World, to->side, to->dead) && m_canAct())
        return PlayerCharacter::Get();
    return apHitter;
}

HitRoute Fighting::Route(const Body* apFrom, const Body* apTo, Actor* apVictim, bool aReflection) const
{
    // 13723 can run actor jobs before the spawn returns its handle to the combat view.
    const auto victim = apTo ? apTo->side
                             : (m_copies.Owns(apVictim) ? CombatSide::UnboundCopy : CombatSide::Npc);
    const bool together = apFrom && apTo && apFrom != apTo &&
                          CombatCallbacks::RideTogether(apFrom->side, apTo->side, apFrom->mount, apTo->mount);
    return CombatCallbacks::Route(apFrom ? apFrom->side : CombatSide::World, victim, together, aReflection);
}

void Fighting::Deal(Actor* apActor, Actor* apTarget, void* apArrow, bool aLeft,
                    Engine::SignatureOf<38627>* apReal) const
{
    const auto view = Read();
    if (!view || !view->input)
        return apReal(apActor, apTarget, apArrow, aLeft);
    const auto* source = view->Find(apActor);
    const auto* target = view->Find(apTarget);
    if ((source && source->Player() && !m_canAct()) || Route(source, target, apTarget) == HitRoute::Ignore)
        return;
    const ScopedSet swing(s_swing, apActor);
    const ScopedSet guard(s_friendly, WithoutCredit(source, target));
    apReal(apActor, apTarget, apArrow, aLeft);
}

uint64_t Fighting::Process(TESObjectREFR* apTarget, HitData* apHit, Engine::SignatureOf<38586>* apReal) const
{
    if (!apHit || !apTarget || apTarget->formType != Actor::Type)
        return apReal(apTarget, apHit);
    auto* victim = static_cast<Actor*>(apTarget);
    const auto view = Read();
    if (!view || !view->input)
        return Route(nullptr, nullptr, victim) == HitRoute::Ignore ? 0 : apReal(apTarget, apHit);
    // 38185 supplies no actor aggressor. Decide before 38586 can queue, stagger or send OnHit.
    const Reference source(apHit->aggressor);
    auto* attacker = source.Get();
    const auto* from = view->Find(attacker);
    const auto* to = view->Find(victim);
    if (from && from->Player() && !m_canAct())
        return 0;
    ImpactFrame frame{victim, attacker, Route(from, to, victim)};
    if (frame.route == HitRoute::Ignore)
        return 0;
    if (frame.route == HitRoute::Relay)
        frame.hit = {from->life, to->life};
    const ScopedSet scope(s_impact, &frame);
    const ScopedSet friendly(s_friendly, WithoutCredit(from, to));
    const auto result = apReal(apTarget, apHit);
    if (frame.route == HitRoute::Relay && (frame.hit.damage > 0 || frame.hit.stagger > 0 || frame.hit.contact) &&
        m_canAct())
        Relay(*view->input, frame.hit);
    return result;
}

bool Fighting::Protected(Actor* apActor) const
{
    return m_protected(apActor);
}

void Fighting::Value(ActiveEffect* apEffect, Actor* apTarget, float aValue, unsigned aFlags,
                     Engine::SignatureOf<35086>* apReal) const
{
    if (!Active())
        return apReal(apEffect, apTarget, aValue, aFlags);
    if (apTarget && aValue > 0 && m_copies.Mode(apTarget) != ActorMode::Local && HealsHealth(apEffect, aValue))
        return;
    // Already judged by AddTarget on this actor's game. Do not send a second strike.
    const ScopedSet scope(s_valueTarget, apTarget);
    apReal(apEffect, apTarget, aValue, aFlags);
}

bool Fighting::Damage(Actor* apVictim, float aDamage, Actor* apHitter, bool aRaw,
                      Engine::SignatureOf<37335>* apReal) const
{
    const auto view = Read();
    if (!view)
        return apReal(apVictim, aDamage, apHitter, aRaw);
    if (m_protected(apVictim))
        return false;
    if (apVictim && apVictim == s_valueTarget)
        return m_copies.Mode(apVictim) == ActorMode::Local && apReal(apVictim, aDamage, apHitter, aRaw);
    const bool reflected = !s_impact && s_swing && s_swing == apVictim;
    const auto* from = view->Find(apHitter);
    const auto* to = view->Find(apVictim);
    const auto route = Route(from, to, apVictim, reflected);
    if (route == HitRoute::Native)
    {
        if (m_copies.Mode(apVictim) != ActorMode::Local)
            return false;
        return apReal(apVictim, aDamage, apHitter, aRaw);
    }
    if (route != HitRoute::Relay || !m_canAct() || apVictim->IsInKillMove() ||
        EngineVirtual(apVictim->magicTarget).IsInvulnerable())
        return false;
    // 26503 selects the incoming multiplier by comparing its argument to
    // g_thePlayer. The remote player's native body here is a Character.
    const auto* difficultyTarget = to->Player() ? PlayerCharacter::Get() : apVictim;
    const auto damage = GameplayFormulas::CalculateRealDamage(difficultyTarget, aDamage, aRaw);
    if (!std::isfinite(damage) || damage <= 0)
        return false;
    if (s_impact && s_impact->Matches(apVictim, apHitter))
        s_impact->hit.damage += damage;
    else
        Relay(*view->input, {from->life, to->life, damage});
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
    if (!Active() || !apHitter || aDelta >= 0 || !m_canAct())
        return;
    const auto view = Read();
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
    const auto view = Read();
    const auto* from = view ? view->Find(apHitter) : nullptr;
    const auto* to = view ? view->Find(apVictim) : nullptr;
    return (from && from->side == CombatSide::OtherPlayer) ||
           (to && (to->side == CombatSide::OtherPlayer || to->side == CombatSide::NpcCopy));
}

std::optional<int32_t> Fighting::Tolerance(const Strike& aHit) const
{
    const auto view = Read();
    if (!view)
        return {};
    const auto victim = view->Resolve(aHit.victim);
    const auto hitter = view->Resolve(aHit.attacker);
    if (!victim.Get() || !hitter.Get())
        return {};
    const auto relation = victim.Get()->GetFactionReaction(hitter.Get());
    if (relation != 2 && relation != 3 && victim.Get()->GetCommandingActor() != hitter.Get())
        return {};
    if (victim.Get()->formFlags & 0x100000)
        return 1000;
    const bool combat = victim.Get()->pCombatController != nullptr;
    const VersionDbPtr<int32_t> allowed(relation == 3 ? (combat ? 370670 : 370673) : (combat ? 370676 : 370679));
    const auto* value = allowed.Get();
    return value ? *value : 0;
}

HitResult Fighting::Apply(const Strike& aHit, HitReaction aReaction)
{
    const auto view = Read();
    if (!view || !m_canAct())
        return HitResult::Refused;
    const auto target = view->Resolve(aHit.victim);
    const auto hitter = view->Resolve(aHit.attacker);
    auto* victim = target.Get();
    auto* attacker = hitter.Get();
    if (!victim || !attacker || !victim->currentProcess)
        return HitResult::Unavailable;
    ENGINE_FUNCTION(godMode, 40501);
    const auto valid = [&] {
        return Read() == view && m_canAct() && !victim->IsDeleted() && !attacker->IsDeleted() && !victim->IsDead() &&
               !m_protected(victim) && !victim->IsInKillMove();
    };
    const auto vulnerable = [&] {
        return !EngineVirtual(victim->magicTarget).IsInvulnerable() && (victim != PlayerCharacter::Get() || !godMode());
    };
    if (!valid() || !vulnerable() || Together(attacker, victim) || m_copies.Mode(victim) != ActorMode::Local)
        return HitResult::Refused;
    if (aHit.contact)
    {
        auto* events = EventDispatcherManager::Get();
        if (!events)
            return HitResult::Unavailable;
        const TESHitEvent event{victim, attacker, aHit.contact->weapon, 0, aHit.contact->flags};
        events->hitEvent.PushEvent(&event);
        if (!valid() || !vulnerable())
            return HitResult::Refused;
    }
    if (aHit.damage > 0)
    {
        // 37335 releases bleedout for a permitted finisher before 38468.
        if (victim->actorState.IsEssentialDown() && victim->CanBeKilledBy(attacker))
            victim->actorState.ReleaseEssentialDown();
        victim->DamageHealth(aHit.damage, attacker);
        if (!valid())
            return HitResult::Applied;
    }
    if (aReaction != HitReaction::None)
    {
        const ScopedSet reactive(s_reacting, victim);
        const ScopedSet angry(s_anger, aReaction == HitReaction::Anger ? victim : nullptr);
        ENGINE_FUNCTION(aggression, 37671);
        ENGINE_FUNCTION(attacked, 38626);
        attacked(victim, attacker, 0, aggression(victim));
    }
    if (aHit.stagger > 0 && valid())
    {
        ENGINE_FUNCTION(stagger, 37710);
        stagger(victim, aHit.stagger, attacker);
    }
    return HitResult::Applied;
}

bool Fighting::Killed(const ActorKillCredit* apEvent) const
{
    if (!Active() || !apEvent || !m_canAct())
        return false;
    const auto view = Read();
    const auto* source = view ? view->Find(apEvent->killer) : nullptr;
    const auto* victim = view ? view->Find(apEvent->victim) : nullptr;
    // 37011 is only the statistics sink. Other listeners still see the death.
    if (WithoutCredit(source, victim))
        return true;
    if (source && source->Player() && victim && victim->side == CombatSide::Npc)
        view->input->Killed({source->life, victim->life});
    return false;
}

bool Fighting::Fall(const ActorKey& aCopy, std::optional<ActorLife> aKiller)
{
    if (!m_canAct() || !Read())
        return false;
    const auto ref = m_copies.Resolve(aCopy);
    if (!ref.Get() || m_protected(ref.Get()))
        return false;
    if (ref.Get()->IsDead())
        return true;
    return m_die(aCopy, aKiller);
}

bool Fighting::Award(ActorLife aVictim)
{
    const auto view = Read();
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
    const auto view = Read();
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
    if (!s_anger && !m_hostility.load(std::memory_order_relaxed))
        return false;
    const auto view = Read();
    if (!view)
        return false;
    const auto* actor = view->Find(apActor);
    const auto* other = view->Find(apOther);
    if (!actor || actor->side != CombatSide::Npc || !other || !other->Player() || other->dead || !m_canAct())
        return false;
    const auto it = view->opponents.find(actor->life.actor);
    return s_anger == apActor || (it != view->opponents.end() && it->second.npc == actor->life && it->second.hostile);
}
} // namespace Coop::Native
