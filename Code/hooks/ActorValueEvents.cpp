#include <ActorValueEvents.h>

#include <Actor.h>
#include <characters/ActorDeathChangeEvent.h>
#include <characters/ActorValueChangeEvent.h>
#include <Events/EventDispatcher.h>
#include <ActorExtension.h>
#include <actorstate/DeathActions.h>
#include <Events.h>
#include <Misc/ActorState.h>
#include <core/World.h>

#include <atomic>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/Actor.h>

static_assert((DeathActions::kDying >> 21) == ActorState::kLifeDying);
extern thread_local bool g_forceAnimation;

namespace ActorValueEvents
{
namespace
{
std::atomic<bool> s_active = false;
uint32_t s_users = 0;

// 38470: every nonzero base/modifier write calls the engine's update sinks after storing the value.
struct Update : Hooks::Detour<38470>
{
    static void Hook(Actor* apActor, uint32_t aValue, float aOldValue, float aDelta, Actor* apSource)
    {
        Real(apActor, aValue, aOldValue, aDelta, apSource);
        if (s_active && apActor)
            World::Post(ActorValueChangeEvent{apActor->formID, aValue});
    }
};

// Actor::Resurrect (37321): the 1.6.1170 body consumes only resetInventory (DL).
struct Resurrect : Hooks::Detour<37321>
{
    static void Hook(Actor* apActor, bool aResetInventory)
    {
        if (!s_active)
        {
            Real(apActor, aResetInventory);
            return;
        }
        const bool cWasDead = apActor->IsDead();
        const auto cAction = ExtensionOf(*apActor)->LatestAnimation.Read();
        std::optional<uint64_t> tick;
        if (cAction.ActionId && DeathActions::IsDying(cAction.State1))
            tick = cAction.Tick;
        DeathActions::WithLocalReset(g_forceAnimation, [&] { Real(apActor, aResetInventory); });
        ExtensionOf(*apActor)->DiesByClip.store(false, std::memory_order_release);
        if (s_active && cWasDead != apActor->IsDead())
            World::Post(ActorDeathChangeEvent{apActor->formID, true, true, tick});
    }
};

// Character::FinishReanimate (38820): a Reanimate effect's actor up in life state 4, with no death event.
struct FinishReanimate : Hooks::Detour<38820>
{
    static void Hook(Actor* apActor)
    {
        const bool cWasDead = apActor->IsDead();
        Real(apActor);
        ExtensionOf(*apActor)->DiesByClip.store(false, std::memory_order_release);
        if (s_active && cWasDead && !apActor->IsDead())
            World::Post(ActorDeathChangeEvent{.FormId = apActor->formID, .Reanimated = true});
    }
};

struct DeathSink final : BSTEventSink<TESDeathEvent>
{
    BSTEventResult OnEvent(const TESDeathEvent* apEvent, const EventDispatcher<TESDeathEvent>*) override
    {
        if (s_active && apEvent && apEvent->pActorDying)
            World::Post(ActorDeathChangeEvent{apEvent->pActorDying->formID, apEvent->isDead});
        return BSTEventResult::kOk;
    }
};
DeathSink s_death;

Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<Update>();
    Hooks::Install<Resurrect>();
    Hooks::Install<FinishReanimate>();
});
} // namespace

void Start() noexcept
{
    if (s_users++ != 0)
        return;
    s_active = true;
    if (auto* pEvents = EventDispatcherManager::Get())
        pEvents->deathEvent.RegisterSink(&s_death);
}

void Stop() noexcept
{
    if (!ReleaseUser(s_users))
        return;
    s_active = false;
    if (auto* pEvents = EventDispatcherManager::Get())
        pEvents->deathEvent.UnRegisterSink(&s_death);
}
} // namespace ActorValueEvents
