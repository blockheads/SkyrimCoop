#include <AiStateEvents.h>
#include <HookSwitch.h>
#include <Hooks/Sides.h>

#include <Actor.h>
#include <BSCore/LockOrder.h>
#include <AI/AIProcess.h>
#include <ActorExtension.h>
#include <Combat/CombatController.h>
#include <Combat/CombatGroup.h>
#include <CopyCombatGroups.h>
#include <crime/DetectionRules.h>
#include <actorstate/AiStateChangeEvent.h>
#include <Events/EventDispatcher.h>
#include <Events.h>
#include <PlayerCharacter.h>
#include <core/World.h>
#include <core/WorldGate.h>

#include <atomic>
#include <mutex>
#include <ScopedSet.h>
#include <Functions/AI.h>
#include <Functions/Actor.h>

namespace AiStateEvents
{
namespace
{
// Each runs where the engine sends it (the AI's job threads too): the change is queued.
void Raise(const TESObjectREFR* apActor) noexcept
{
    if (apActor)
        World::Post(AiStateChangeEvent{apActor->formID});
}

struct PackageSink final : BSTEventSink<TESPackageEvent>
{
    BSTEventResult OnEvent(const TESPackageEvent* apEvent, const EventDispatcher<TESPackageEvent>*) override
    {
        if (apEvent)
            Raise(apEvent->actor);
        return BSTEventResult::kOk;
    }
};

struct CombatSink final : BSTEventSink<TESCombatEvent>
{
    BSTEventResult OnEvent(const TESCombatEvent* apEvent, const EventDispatcher<TESCombatEvent>*) override
    {
        if (apEvent)
            Raise(apEvent->actor);
        return BSTEventResult::kOk;
    }
};

// A death ends the actor's package and combat without their own events.
struct DeathSink final : BSTEventSink<TESDeathEvent>
{
    BSTEventResult OnEvent(const TESDeathEvent* apEvent, const EventDispatcher<TESDeathEvent>*) override
    {
        if (apEvent)
            Raise(apEvent->pActorDying);
        return BSTEventResult::kOk;
    }
};

// A scene began or ended: its actors are not in the event.
struct SceneSink final : BSTEventSink<TESSceneEvent>
{
    BSTEventResult OnEvent(const TESSceneEvent*, const EventDispatcher<TESSceneEvent>*) override
    {
        World::Post(AiStateChangeEvent{});
        return BSTEventResult::kOk;
    }
};

// It sat in or stood from a furniture (AIProcess::SetSitSleepState 39912 sends both).
struct FurnitureSink final : BSTEventSink<TESFurnitureEvent>
{
    BSTEventResult OnEvent(const TESFurnitureEvent* apEvent, const EventDispatcher<TESFurnitureEvent>*) override
    {
        if (apEvent)
            Raise(apEvent->actor);
        return BSTEventResult::kOk;
    }
};

PackageSink s_package;
FurnitureSink s_furniture;
CombatSink s_combat;
DeathSink s_death;
SceneSink s_scene;
std::atomic<uint32_t> s_users{0};

// CombatController::SetTarget (33235), from Actor::UpdateCombat: writes Actor::currentCombatTarget (+0x104). A
// switch inside a fight sends no TESCombatEvent (that is a combat state change).
struct SetCombatTarget : Hooks::Detour<33235>
{
    static void Hook(CombatController* apController, Actor* apTarget)
    {
        Real(apController, apTarget);
        if (s_users.load(std::memory_order_relaxed))
            Raise(apController->GetAttacker());
    }
};

std::mutex s_foesLock;
std::vector<uint32_t> s_foes;

// PlayerCharacter::UpdateInCombat (41238) recounts the player's in-combat flag each update; no event says it changed,
// nor that the groups targeting it did (its copy's fight without a group of its own: CopyCombat::PlayerGroup).
struct UpdatePlayerInCombat : Hooks::Detour<41238>
{
    static void Hook(PlayerCharacter* apPlayer, float aDelta)
    {
        const bool cWas = apPlayer->IsFlaggedInCombat();
        Real(apPlayer, aDelta);
        if (!s_users.load(std::memory_order_relaxed))
            return;
        auto foes = CopyCombatGroups::PlayerFoes(*apPlayer);
        bool foesChanged = false;
        {
            std::lock_guard cLock(s_foesLock);
            foesChanged = foes != s_foes;
            if (foesChanged)
                s_foes = std::move(foes);
        }
        if (foesChanged || cWas != apPlayer->IsFlaggedInCombat())
            Raise(apPlayer);
    }
};

// Out of line: a lock order it starts stays ours on the checker's stacks (LockOrder::IgnoreFrames below).
__declspec(noinline) static void RaiseTargetChanges(CombatGroup* apGroup)
{
    const BSReadLockGuard lock(apGroup->lock);
    uint64_t hash = 0xCBF29CE484222325ull;
    for (const CombatTarget& cTarget : apGroup->targets)
        hash = (hash ^ cTarget.targetHandle) * 0x100000001B3ull;
    for (const CombatMember& cMember : apGroup->members)
    {
        auto* pActor = Cast<Actor>(TESObjectREFR::GetByHandle(cMember.hMember.handle.iBits));
        if (pActor && pActor->GetExtension()->GroupTargetsSent.exchange(hash, std::memory_order_relaxed) != hash)
            Raise(pActor);
    }
}

// CombatGroup's update (44703): a target change marks each member changed; a group of copies holds its owners' fight
// and is not updated (combat-targets.md, "A copy's combat").
struct UpdateCombatGroup : Hooks::Detour<44703>
{
    static void Hook(CombatGroup* apGroup)
    {
        const WorldGate::Reader cWorld;
        if (cWorld && CopyCombatGroups::HeldByOwners(*apGroup))
            return;
        Real(apGroup);
        if (cWorld && s_users.load(std::memory_order_relaxed))
            RaiseTargetChanges(apGroup);
    }
};

// Actor::ProcessTracking (38009, vfunc 0x122, from Actor::UpdateAnimation, copies too): turns the head to the
// highest set headtrack slot. The AI, packages and scripts set the slots (HighProcessData::SetHeadtrackTarget 39783)
// without an event: an owner's change is noticed here. A copy's are its owner's (Copy/HeadTracking.cpp).
struct ProcessTracking : Hooks::OnOwned<38009>
{
    static void Hook(OwnedRef aOwned, float aDelta, NiAVObject* apObject)
    {
        HighProcessData* pHigh = aOwned->currentProcess ? aOwned->currentProcess->highProcess : nullptr;
        if (!pHigh || !s_users.load(std::memory_order_relaxed))
            return Real(aOwned.Get(), aDelta, apObject);
        auto& seen = aOwned->GetExtension()->HeadTrack;
        Real(aOwned.Get(), aDelta, apObject);
        const auto cTargets = pHigh->GetHeadTrackTargets();
        bool changed = false;
        for (size_t i = 0; i < cTargets.size(); ++i)
            changed |= seen[i].exchange(cTargets[i], std::memory_order_relaxed) != cTargets[i];
        if (changed)
            Raise(aOwned.Get());
    }
};

// AIProcess::SetCommandingActor (39950): fired when Reanimate/Summon assigns or clears an actor's commander live.
struct SetCommandingActor : Hooks::Detour<39950>
{
    static int Hook(AIProcess* apThis, uint32_t* apCommanderHandle, Actor* apActor, void* apEffect)
    {
        const int cResult = Real(apThis, apCommanderHandle, apActor, apEffect);
        if (apActor && s_users.load(std::memory_order_relaxed))
            World::Post(AiStateChangeEvent{apActor->formID});
        return cResult;
    }
};

Hooks::Initializer s_aiStateHooks(
    []
    {
        const HookGate cGate(__FILE__);
        Hooks::Install<SetCombatTarget>();
        Hooks::Install<UpdateCombatGroup>();
        // Every combat group's update: its group-then-path lock order is the engine's (lock-order.md).
        LockOrder::IgnoreFrames(Hooks::EntryOf<UpdateCombatGroup>());
        Hooks::Install<ProcessTracking>();
        Hooks::Install<UpdatePlayerInCombat>();
        Hooks::Install<SetCommandingActor>();
    });
} // namespace

bool Started() noexcept
{
    return s_users.load(std::memory_order_relaxed) != 0;
}

std::vector<uint32_t> PlayerFoes() noexcept
{
    std::lock_guard cLock(s_foesLock);
    return s_foes;
}

void Start() noexcept
{
    auto* pEvents = EventDispatcherManager::Get();
    if (!pEvents || s_users++ != 0)
        return;
    pEvents->packageEvent.RegisterSink(&s_package);
    pEvents->combatEvent.RegisterSink(&s_combat);
    pEvents->deathEvent.RegisterSink(&s_death);
    pEvents->sceneEvent.RegisterSink(&s_scene);
    pEvents->furnitureEvent.RegisterSink(&s_furniture);
}

void Stop() noexcept
{
    auto* pEvents = EventDispatcherManager::Get();
    if (!pEvents || !ReleaseUser(s_users))
        return;
    pEvents->packageEvent.UnRegisterSink(&s_package);
    pEvents->combatEvent.UnRegisterSink(&s_combat);
    pEvents->deathEvent.UnRegisterSink(&s_death);
    pEvents->sceneEvent.UnRegisterSink(&s_scene);
    pEvents->furnitureEvent.UnRegisterSink(&s_furniture);
    std::lock_guard cLock(s_foesLock);
    s_foes.clear();
}
} // namespace AiStateEvents
