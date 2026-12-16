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

CombatSide SideOf(const Fighting::Body* apBody)
{
    return apBody ? apBody->side : CombatSide::World;
}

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
        if (apEvent && s_impact)
        {
            const ContactSample event{apEvent->hit == s_impact->victim, apEvent->hitter == s_impact->hitter,
                                      apEvent->source, apEvent->projectile, apEvent->flags};
            if (const auto contact = event.Evidence(s_impact->route, s_impact->hit.contact.has_value()))
                s_impact->hit.contact = *contact;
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
    if (to && CombatCallbacks::PlayerFinisher(SideOf(from), to->side, to->dead) && m_canAct())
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
    return CombatCallbacks::Route(SideOf(apFrom), victim, together, aReflection);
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
    if (frame.route == HitRoute::Relay && CombatCallbacks::HasImpact(frame.hit) && m_canAct())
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
    if (apTarget && aValue > 0 && CombatCallbacks::BlockHealing(m_copies.Mode(apTarget), HealsHealth(apEffect, aValue)))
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
    const auto* from = view->Find(apHitter);
    const auto* to = view->Find(apVictim);
    DamageFacts facts;
    facts.protect = m_protected(apVictim);
    facts.effect = apVictim && apVictim == s_valueTarget;
    facts.route = Route(from, to, apVictim, !s_impact && s_swing && s_swing == apVictim);
    facts.mode = m_copies.Mode(apVictim);
    facts.playing = m_canAct();
    if (facts.route == HitRoute::Relay)
    {
        facts.killMove = apVictim->IsInKillMove();
        facts.invulnerable = EngineVirtual(apVictim->magicTarget).IsInvulnerable();
    }
    switch (CombatCallbacks::Damage(facts))
    {
    case DamageStep::Native:
        return apReal(apVictim, aDamage, apHitter, aRaw);
    case DamageStep::Block:
        return false;
    case DamageStep::Relay:
        break;
    }
    const auto* difficultyTarget =
        CombatCallbacks::UsesPlayerDifficulty(to->side) ? PlayerCharacter::Get() : apVictim;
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
    const auto* hitter = view ? view->Find(apHitter) : nullptr;
    if (victim && hitter && CombatCallbacks::RecordsInjury(hitter->side, victim->side, aDelta))
        view->input->LostHealth(victim->life, hitter->life, -aDelta);
}

bool Fighting::IgnoreSkill()
{
    return s_friendly;
}

bool Fighting::IgnoreAttack(Actor* apVictim, Actor* apHitter) const
{
    const auto view = Read();
    const auto* from = view ? view->Find(apHitter) : nullptr;
    const auto* to = view ? view->Find(apVictim) : nullptr;
    return CombatCallbacks::IgnoreAttack(SideOf(from), SideOf(to), s_reacting == apVictim);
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
    const auto tolerance = CombatCallbacks::Tolerance(
        {victim.Get()->GetFactionReaction(hitter.Get()),
         victim.Get()->GetCommandingActor() == hitter.Get(), (victim.Get()->formFlags & 0x100000) != 0,
         victim.Get()->pCombatController != nullptr});
    const auto read = [](uint32_t aSetting) {
        const VersionDbPtr<int32_t> allowed(aSetting);
        const auto* value = allowed.Get();
        return value ? *value : 0;
    };
    switch (tolerance.source)
    {
    case ToleranceSource::None:
        return {};
    case ToleranceSource::Fixed:
        return tolerance.hits;
    case ToleranceSource::FriendFighting:
        return read(370670);
    case ToleranceSource::Friend:
        return read(370673);
    case ToleranceSource::AllyFighting:
        return read(370676);
    case ToleranceSource::Ally:
        return read(370679);
    }
    return {};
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
    const auto look = [&] {
        StrikeTarget facts;
        facts.current = Read() == view && m_canAct() && !victim->IsDeleted() && !attacker->IsDeleted();
        facts.mode = m_copies.Mode(victim);
        facts.dead = victim->IsDead();
        facts.protect = m_protected(victim);
        facts.killMove = victim->IsInKillMove();
        facts.invulnerable = EngineVirtual(victim->magicTarget).IsInvulnerable();
        facts.god = victim == PlayerCharacter::Get() && godMode();
        facts.together = Together(attacker, victim);
        return facts;
    };
    if (!CombatCallbacks::CanStrike(look()))
        return HitResult::Refused;
    if (aHit.contact)
    {
        auto* events = EventDispatcherManager::Get();
        if (!events)
            return HitResult::Unavailable;
        const TESHitEvent event{victim, attacker, aHit.contact->weapon, 0, aHit.contact->flags};
        events->hitEvent.PushEvent(&event);
        if (!CombatCallbacks::CanStrike(look()))
            return HitResult::Refused;
    }
    if (aHit.damage > 0)
    {
        // 37335 releases bleedout for a permitted finisher before 38468.
        if (victim->actorState.IsEssentialDown() && victim->CanBeKilledBy(attacker))
            victim->actorState.ReleaseEssentialDown();
        victim->DamageHealth(aHit.damage, attacker);
        if (!CombatCallbacks::CanFinishStrike(look()))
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
    if (aHit.stagger > 0 && CombatCallbacks::CanFinishStrike(look()))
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
    switch (CombatCallbacks::Kill(SideOf(source), SideOf(victim), source == victim))
    {
    case KillNotice::Native:
        return false;
    case KillNotice::Suppress:
        return true;
    case KillNotice::Report:
        view->input->Killed({source->life, victim->life});
        return false;
    }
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
    if (!actor || !other || !m_canAct())
        return false;
    const auto it = view->opponents.find(actor->life.actor);
    return CombatCallbacks::Provoked(it == view->opponents.end() ? nullptr : &it->second, actor->life, actor->side,
                                     other->side, other->dead, s_anger == apActor);
}
} // namespace Coop::Native
