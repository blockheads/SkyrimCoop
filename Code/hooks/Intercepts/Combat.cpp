#include <Functions/Havok.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Combat.h>
#if COOP_TEST_HARNESS
#include <atomic>
#endif

namespace Hooks
{
namespace
{
CombatCallbacks s_combat{};
#if COOP_TEST_HARNESS
std::atomic<SwingObserver> s_swingObserver;
#endif

struct CanBeKilledBy : Detour<37229>
{
    static bool Hook(Actor* apVictim, Actor* apHitter)
    {
        return Real(apVictim, s_combat.eligibility ? s_combat.eligibility(apVictim, apHitter) : apHitter);
    }
};

struct Damage : Detour<37335>
{
    static bool Hook(Actor* apVictim, float aDamage, Actor* apHitter, bool aRaw)
    {
        return s_combat.damage ? s_combat.damage(apVictim, aDamage, apHitter, aRaw, &Real)
                               : Real(apVictim, aDamage, apHitter, aRaw);
    }
};

struct Deal : Detour<38627>
{
    static void Hook(Actor* apActor, Actor* apTarget, void* apArrow, bool aLeft)
    {
        if (s_combat.deal)
            return s_combat.deal(apActor, apTarget, apArrow, aLeft, &Real);
        Real(apActor, apTarget, apArrow, aLeft);
    }
};

struct Stagger : Detour<37710>
{
    static void Hook(Actor* apVictim, float aMagnitude, Actor* apHitter)
    {
        if (!s_combat.stagger || !s_combat.stagger(apVictim, aMagnitude, apHitter))
            Real(apVictim, aMagnitude, apHitter);
    }
};

struct KillStatistics : Detour<37011>
{
    static uint32_t Hook(ActorKillStats* apSink, const ActorKillCredit* apEvent,
                         const EventDispatcher<ActorKillCredit>* apSource)
    {
        if (s_combat.killed && s_combat.killed(apEvent))
            return 0;
        return Real(apSink, apEvent, apSource);
    }
};

struct Health : Detour<38606>
{
    static void Hook(Actor* apVictim, Actor* apHitter, float aDelta)
    {
        Real(apVictim, apHitter, aDelta);
        if (s_combat.health)
            s_combat.health(apVictim, apHitter, aDelta);
    }
};

struct Attacked : Detour<38626>
{
    static void Hook(Actor* apVictim, Actor* apHitter, uint64_t aFlags, uint32_t aAggression)
    {
        if (!s_combat.ignoreAttack || !s_combat.ignoreAttack(apVictim, apHitter))
            Real(apVictim, apHitter, aFlags, aAggression);
    }
};

struct Skill : Detour<40488>
{
    static void Hook(PlayerCharacter* apPlayer, int32_t aSkill, float aExperience, TESForm* apObject, uint32_t aAction)
    {
        if (s_combat.ignoreSkill && s_combat.ignoreSkill())
            return;
        Real(apPlayer, aSkill, aExperience, apObject, aAction);
        if (s_combat.skillUsed)
            s_combat.skillUsed(aSkill, aExperience);
    }
};

struct Swing : Detour<38628>
{
    static void* Hook(void* apActor)
    {
        return s_combat.swing ? s_combat.swing(apActor, &Real) : Real(apActor);
    }
};

struct InCone : Detour<47297>
{
    static constexpr bool kRecorded = false;
    static bool Hook(Actor* apActor, TESObjectREFR* apTarget, const float* apFrom, const float* apTo, void* apData,
                     float aMultiplier, float* apAngle, bool aIgnore)
    {
        if (s_combat.together && s_combat.together(apActor, apTarget))
            return false;
        return Real(apActor, apTarget, apFrom, apTo, apData, aMultiplier, apAngle, aIgnore);
    }
};

struct Sweep : Detour<25931>
{
    static constexpr bool kRecorded = false;
    static bool Hook(void* apCollector, void* apWorld, const float* apFrom, const float* apDirection, float aLength)
    {
        const bool hit = Real(apCollector, apWorld, apFrom, apDirection, aLength) &&
                         (!s_combat.sweep || s_combat.sweep(apCollector));
#if COOP_TEST_HARNESS
        if (const auto observe = s_swingObserver.load())
            observe(apCollector, apFrom, apDirection, aLength, hit);
#endif
        return hit;
    }
};

struct Impact : Detour<44204>
{
    static bool Hook(Projectile* apShot, void* apCollector)
    {
        if (s_combat.impact)
            s_combat.impact(apShot, apCollector);
        return Real(apShot, apCollector);
    }
};

struct StopCombat : Detour<38566>
{
    static void Hook(Actor* apActor)
    {
        if (s_combat.stop)
            return s_combat.stop(apActor, &Real);
        Real(apActor);
    }
};

struct StartGroup : Detour<46873>
{
    static CombatController* Hook(CombatManager* apManager, Actor* apActor, Actor* apTarget)
    {
        if (s_combat.copy && s_combat.copy(apActor))
            return nullptr;
        return Real(apManager, apActor, apTarget);
    }
};

struct JoinGroup : Detour<46874>
{
    static CombatController* Hook(CombatManager* apManager, Actor* apActor, CombatGroup* apGroup)
    {
        if (s_combat.copy && s_combat.copy(apActor))
            return nullptr;
        return Real(apManager, apActor, apGroup);
    }
};

struct UpdateGroup : Detour<44703>
{
    static constexpr bool kRecorded = false;
    static void Hook(CombatGroup* apGroup)
    {
        if (!s_combat.held || !s_combat.held(apGroup))
            Real(apGroup);
    }
};

struct UpdateCombat : Detour<38565>
{
    static constexpr bool kRecorded = false;
    static void Hook(Actor* apActor)
    {
        if (!s_combat.update || !s_combat.update(apActor))
            Real(apActor);
    }
};

struct SelectTarget : Detour<47191>
{
    static constexpr bool kRecorded = false;
    static uint32_t* Hook(CombatTargetSelectorStandard* apSelector, uint32_t* apResult)
    {
        auto* result = Real(apSelector, apResult);
        if (s_combat.select)
            s_combat.select(apSelector, result);
        return result;
    }
};

struct Hostile : Detour<37537>
{
    static constexpr bool kRecorded = false;
    static bool Hook(Actor* apActor, Actor* apOther)
    {
        return (s_combat.hostile && s_combat.hostile(apActor, apOther)) || Real(apActor, apOther);
    }
};

struct Reaction : Detour<37666>
{
    static constexpr bool kRecorded = false;
    static int32_t Hook(Actor* apActor, Actor* apOther)
    {
        return s_combat.hostile && s_combat.hostile(apActor, apOther) ? 1 : Real(apActor, apOther);
    }
};

struct ComputeReaction : Detour<37667>
{
    static constexpr bool kRecorded = false;
    static int32_t Hook(Actor* apActor, Actor* apOther, bool aFlag)
    {
        if (s_combat.hostile && s_combat.hostile(apActor, apOther))
            return 1;
        return s_combat.reaction ? s_combat.reaction(apActor, apOther, aFlag, &Real) : Real(apActor, apOther, aFlag);
    }
};

struct ShouldAttack : Detour<37534>
{
    static constexpr bool kRecorded = false;
    static bool Hook(Actor* apActor, Actor* apOther, int32_t aAggression, uint8_t aFlags)
    {
        return s_combat.attack ? s_combat.attack(apActor, apOther, aAggression, aFlags, &Real)
                               : Real(apActor, apOther, aAggression, aFlags);
    }
};

Initializer s_combatHooks([] {
    Install<CanBeKilledBy>();
    Install<Damage>();
    Install<Deal>();
    Install<Stagger>();
    Install<KillStatistics>();
    Install<Health>();
    Install<Attacked>();
    Install<Skill>();
    Install<Swing>();
    Install<InCone>();
    Install<Sweep>();
    Install<Impact>();
    Install<StopCombat>();
    Install<StartGroup>();
    Install<JoinGroup>();
    Install<UpdateGroup>();
    Install<UpdateCombat>();
    Install<SelectTarget>();
    Install<Hostile>();
    Install<Reaction>();
    Install<ComputeReaction>();
    Install<ShouldAttack>();
});
} // namespace

#if COOP_TEST_HARNESS
void SetSwingObserver(SwingObserver aObserve)
{
    s_swingObserver.store(aObserve);
}
#endif

void SetCombatCallbacks(CombatCallbacks aCallbacks)
{
    s_combat = aCallbacks;
}

uint64_t ProcessHit(TESObjectREFR* apTarget, HitData* apHit, Engine::SignatureOf<38586>* apReal)
{
    return s_combat.process ? s_combat.process(apTarget, apHit, apReal) : apReal(apTarget, apHit);
}
} // namespace Hooks
