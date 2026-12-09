#include <Combat/Traps.h>
#include <Combat/TrapData.h>

#include <Actor.h>
#include <Combat/HitOwnership.h>
#include <Events/EventDispatcher.h>
#include <combat/TrapEvents.h>
#include <core/RunnerService.h>
#include <core/TransportService.h>
#include <combat/TrapRules.h>
#include <Combat/WorldHits.h>
#include <core/World.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <algorithm>
#include <ScopedSet.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>

namespace
{
thread_local bool t_fromRequest = false;

// The VM's sink on TESTrapHitEvent (53999): OnTrapHitStart, OnTrapHitStop, OnTrapHit on the trap's scripts. Raised in
// the physics step.
struct TrapHitSink : Hooks::Detour<53999>
{
    static uint32_t Hook(void* apThis, const TESTrapHitEvent* apEvent, void* apSource)
    {
        Actor* pTarget = apEvent ? Cast<Actor>(apEvent->target) : nullptr;
        if (!pTarget || !apEvent->trap)
            return Real(apThis, apEvent, apSource);
        World& world = World::Get();
        switch (TrapRules::OfContact(world.GetTransport().IsOnline(), world.IsHosting(), HitRules::PartyOf(pTarget), t_fromRequest))
        {
        case TrapRules::Contact::Raise: return Real(apThis, apEvent, apSource);
        case TrapRules::Contact::Drop: return 0;
        case TrapRules::Contact::AskHost: break;
        }
        if (pTarget->IsDead()) // the sink's own check
            return 0;
        TrapContactEvent event{apEvent->trap->formID, pTarget->formID};
        event.Contact.Type = static_cast<Payloads::TrapContact::Kind>(apEvent->type);
        if (TrapRules::CarriesVectors(apEvent->type))
        {
            std::copy_n(apEvent->velocity, 3, event.Contact.Velocity.begin());
            std::copy_n(apEvent->position, 3, event.Contact.Position.begin());
        }
        event.Contact.Material = apEvent->material;
        event.Contact.Motion = apEvent->motion;
        event.Contact.Initial = apEvent->initial;
        world.GetRunner().Trigger(event);
        return 0;
    }
};

// Actor::DoTrap1 (37509, TESObjectREFR vfunc 0x58, void): a script's ProcessTrapHit on the actor.
struct DoTrap : Hooks::Detour<37509>
{
    static void Hook(Actor* apThis, TrapData& arData)
    {
        World& world = World::Get();
        switch (TrapRules::OfHit(world.GetTransport().IsOnline(), world.IsHosting(), HitRules::PartyOf(apThis)))
        {
        case TrapRules::Hit::Apply: return Real(apThis, arData);
        case TrapRules::Hit::Drop: return;
        case TrapRules::Hit::AskOwner: break;
        }
        const TESObjectREFR* pTrap = TESObjectREFR::GetByHandle(arData.trapHandle);
        TrapHitEvent event{pTrap ? pTrap->formID : 0, apThis->formID};
        event.Hit.Damage = arData.damage;
        event.Hit.Push = arData.push;
        event.Hit.Stagger = arData.stagger;
        std::copy_n(arData.velocity, 3, event.Hit.Velocity.begin());
        std::copy_n(arData.position, 3, event.Hit.Position.begin());
        event.Hit.Material = arData.material;
        world.GetRunner().Trigger(event);
    }

    // Skyrim's own trap hit, past this hook: the owner's judged hit (Traps::Hit).
    static void Plain(Actor* apThis, TrapData& arData)
    {
        Real(apThis, arData);
    }
};

Hooks::Initializer s_trapHooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<TrapHitSink>();
    Hooks::Install<DoTrap>();
});
} // namespace

void Traps::TakeHit(Actor& aActor, const TESObjectREFR* apTrap, const Payloads::TrapHit& acHit) noexcept
{
    TrapData data{};
    data.trapHandle = apTrap ? apTrap->GetHandle().handle.iBits : 0;
    data.damage = acHit.Damage;
    data.push = acHit.Push;
    data.stagger = acHit.Stagger;
    std::ranges::copy(acHit.Velocity, data.velocity);
    std::ranges::copy(acHit.Position, data.position);
    data.material = acHit.Material;
    const WorldHits::JudgedHere cJudged;
    ::DoTrap::Plain(&aActor, data);
}

void Traps::RaiseContact(TESObjectREFR& aTrap, Actor& aCopy, const Payloads::TrapContact& acContact) noexcept
{
    EventDispatcherManager* pEvents = EventDispatcherManager::Get();
    if (!pEvents)
        return;
    TESTrapHitEvent event{};
    event.trap = &aTrap;
    event.target = &aCopy;
    event.type = static_cast<TESTrapHitEvent::Type>(acContact.Type);
    std::ranges::copy(acContact.Velocity, event.velocity);
    std::ranges::copy(acContact.Position, event.position);
    event.material = acContact.Material;
    event.motion = acContact.Motion;
    event.initial = acContact.Initial;
    const ScopedSet cScope(t_fromRequest, true);
    pEvents->trapHitEvent.PushEvent(&event);
}
