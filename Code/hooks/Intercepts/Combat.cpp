#include <Functions/AI.h>
#include <Functions/Actor.h>
#include <Functions/Havok.h>
#include <Functions/Pairs.h>
#include <Functions/References.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Play/Inputs.h>
#include <adapters/Combat/Fighting.h>
#include <adapters/Crime/Justice.h>
#include <adapters/Saves/Progress.h>
#if COOP_TEST_HARNESS
#include <Intercepts/Observers.h>
#endif

namespace Hooks
{
namespace
{
using Coop::Runtime::Combat;
using Coop::Runtime::Crime;

struct CanBeKilledBy : Detour<37229>
{
    static bool Hook(Actor* apVictim, Actor* apHitter)
    {
        return Real(apVictim, Combat().Eligibility(apVictim, apHitter));
    }
};

struct Damage : Detour<37335>
{
    static bool Hook(Actor* apVictim, float aDamage, Actor* apHitter, bool aRaw)
    {
        return Combat().Damage(apVictim, aDamage, apHitter, aRaw, &Real);
    }
};

struct Deal : Detour<38627>
{
    static void Hook(Actor* apActor, Actor* apTarget, void* apArrow, bool aLeft)
    {
        Combat().Deal(apActor, apTarget, apArrow, aLeft, &Real);
    }
};

struct Stagger : Detour<37710>
{
    static void Hook(Actor* apVictim, float aMagnitude, Actor* apHitter)
    {
        if (!Combat().Stagger(apVictim, aMagnitude, apHitter))
            Real(apVictim, aMagnitude, apHitter);
    }
};

struct KillStatistics : Detour<37011>
{
    static uint32_t Hook(ActorKillStats* apSink, const ActorKillCredit* apEvent,
                         const EventDispatcher<ActorKillCredit>* apSource)
    {
        return Combat().Killed(apEvent) ? 0 : Real(apSink, apEvent, apSource);
    }
};

struct Health : Detour<38606>
{
    static void Hook(Actor* apVictim, Actor* apHitter, float aDelta)
    {
        Real(apVictim, apHitter, aDelta);
        Combat().Health(apVictim, apHitter, aDelta);
    }
};

struct Attacked : Detour<38626>
{
    static void Hook(Actor* apVictim, Actor* apHitter, uint64_t aFlags, uint32_t aAggression)
    {
        if (!Combat().IgnoreAttack(apVictim, apHitter))
            Real(apVictim, apHitter, aFlags, aAggression);
    }
};

struct Skill : Detour<40488>
{
    static void Hook(PlayerCharacter* apPlayer, int32_t aSkill, float aExperience, TESForm* apObject, uint32_t aAction)
    {
        if (Combat().IgnoreSkill())
            return;
        Real(apPlayer, aSkill, aExperience, apObject, aAction);
        if (Coop::Runtime::ActionInput())
            Coop::Native::SkillUsed(aSkill, aExperience);
    }
};

struct Swing : Detour<38628>
{
    static void* Hook(void* apActor)
    {
        return Combat().Swing(apActor, &Real);
    }
};

struct InCone : Detour<47297>
{
    static constexpr bool kRecorded = false;
    static bool Hook(Actor* apActor, TESObjectREFR* apTarget, const float* apFrom, const float* apTo, void* apData,
                     float aMultiplier, float* apAngle, bool aIgnore)
    {
        return !Combat().Together(apActor, apTarget) &&
               Real(apActor, apTarget, apFrom, apTo, apData, aMultiplier, apAngle, aIgnore);
    }
};

struct Sweep : Detour<25931>
{
    static constexpr bool kRecorded = false;
    static bool Hook(void* apCollector, void* apWorld, const float* apFrom, const float* apDirection, float aLength)
    {
        const bool hit = Real(apCollector, apWorld, apFrom, apDirection, aLength) && Combat().Sweep(apCollector);
#if COOP_TEST_HARNESS
        if (const auto observe = g_swingObserver.load())
            observe(apCollector, apFrom, apDirection, aLength, hit);
#endif
        return hit;
    }
};

struct Impact : Detour<44204>
{
    static bool Hook(Projectile* apShot, void* apCollector)
    {
        Combat().Impact(apShot, apCollector);
        return Real(apShot, apCollector);
    }
};

struct StopCombat : Detour<38566>
{
    static void Hook(Actor* apActor)
    {
        Combat().Stop(apActor, &Real);
    }
};

struct StartGroup : Detour<46873>
{
    static CombatController* Hook(CombatManager* apManager, Actor* apActor, Actor* apTarget)
    {
        return Combat().Held(apActor) ? nullptr : Real(apManager, apActor, apTarget);
    }
};

struct JoinGroup : Detour<46874>
{
    static CombatController* Hook(CombatManager* apManager, Actor* apActor, CombatGroup* apGroup)
    {
        return Combat().Held(apActor) ? nullptr : Real(apManager, apActor, apGroup);
    }
};

struct UpdateGroup : Detour<44703>
{
    static constexpr bool kRecorded = false;
    static void Hook(CombatGroup* apGroup)
    {
        if (!Combat().Held(apGroup))
            Real(apGroup);
    }
};

struct UpdateCombat : Detour<38565>
{
    static constexpr bool kRecorded = false;
    static void Hook(Actor* apActor)
    {
        if (!Combat().Update(apActor))
            Real(apActor);
    }
};

struct SelectTarget : Detour<47191>
{
    static constexpr bool kRecorded = false;
    static uint32_t* Hook(CombatTargetSelectorStandard* apSelector, uint32_t* apResult)
    {
        auto* result = Real(apSelector, apResult);
        Combat().Select(apSelector, result);
        return result;
    }
};

struct Hostile : Detour<37537>
{
    static constexpr bool kRecorded = false;
    static bool Hook(Actor* apActor, Actor* apOther)
    {
        return Combat().Hostile(apActor, apOther) || Real(apActor, apOther);
    }
};

struct Reaction : Detour<37666>
{
    static constexpr bool kRecorded = false;
    static int32_t Hook(Actor* apActor, Actor* apOther)
    {
        return Combat().Hostile(apActor, apOther) ? 1 : Real(apActor, apOther);
    }
};

struct ComputeReaction : Detour<37667>
{
    static constexpr bool kRecorded = false;
    static int32_t Hook(Actor* apActor, Actor* apOther, bool aFlag)
    {
        return Combat().Hostile(apActor, apOther) ? 1 : Crime().Reaction(apActor, apOther, aFlag, &Real);
    }
};

struct ShouldAttack : Detour<37534>
{
    static constexpr bool kRecorded = false;
    static bool Hook(Actor* apActor, Actor* apOther, int32_t aAggression, uint8_t aFlags)
    {
        return Crime().Attack(apActor, apOther, aAggression, aFlags, &Real);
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
} // namespace Hooks
