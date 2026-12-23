#include <Actor.h>
#include <CallSites.h>
#include <BSCore/LockOrder.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Havok.h>
#include <Functions/Misc.h>
#include <Functions/Papyrus.h>
#include <Functions/References.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Actors.h>
#include <Intercepts/Physics.h>
#include <Intercepts/Scripts.h>
#include <Misc/GameVM.h>
#include <QueuedReference.h>
#include <RuntimeVersion.h>
#include <VersionDb.h>
#include <intrin.h>
#include <spdlog/spdlog.h>

namespace Hooks
{
namespace
{
ActorCallbacks s_callbacks{};

struct ReadLevel : Detour<37334>
{
    static constexpr bool kRecorded = false;
    static uint16_t Hook(const Actor* apActor)
    {
        const auto level = s_callbacks.level ? s_callbacks.level(apActor) : 0;
        return level ? static_cast<uint16_t>(level) : Real(apActor);
    }
};

struct ReadScene : Detour<37247>
{
    static constexpr bool kRecorded = false;
    static BGSScene* Hook(Actor* apActor)
    {
        BGSScene* scene{};
        return s_callbacks.scene && s_callbacks.scene(apActor, scene) ? scene : Real(apActor);
    }
};

struct ReadPackage : Detour<37399>
{
    static constexpr bool kRecorded = false;
    static TESPackage* Hook(const Actor* apActor)
    {
        TESPackage* package{};
        return s_callbacks.currentPackage && s_callbacks.currentPackage(apActor, package) ? package : Real(apActor);
    }
};

struct ClearCachedName : Detour<12769>
{
    static void Hook(ExtraTextDisplayData* apText)
    {
        if (!s_callbacks.keepName || !s_callbacks.keepName(apText))
            Real(apText);
    }
};

struct UpdateAI : Detour<37347>
{
    static void Hook(Actor* apActor, float aDelta)
    {
        if (!s_callbacks.update || !s_callbacks.update(apActor))
            Real(apActor, aDelta);
    }
};

struct ApplyMovement : Detour<37356>
{
    static void Hook(Actor* apActor, float aDelta)
    {
        if (!s_callbacks.move || !s_callbacks.move(apActor, aDelta))
            Real(apActor, aDelta);
    }
};

// The last write of a standing actor's height in a frame, after physics.
struct PlaceFeet : Detour<43690>
{
    static constexpr bool kRecorded = false;
    static char Hook(Actor* apActor)
    {
        const float from = apActor->position.z;
        const char result = Real(apActor);
        if (s_callbacks.feetPlaced)
            s_callbacks.feetPlaced(apActor, from);
        return result;
    }
};

struct CompareFilterInfo : Detour<78553>
{
    // Called on every collision filter query, including parallel Havok jobs.
    static constexpr bool kRecorded = false;
    static bool Hook(void* apFilter, uint32_t aFirst, uint32_t aSecond)
    {
        if (s_callbacks.passThrough && s_callbacks.passThrough(aFirst, aSecond))
            return false;
        if (const auto result = BodyCollision(aFirst, aSecond))
            return *result;
        return Real(apFilter, aFirst, aSecond);
    }
};

struct StartCombat : Detour<38561>
{
    static bool Hook(Actor* apActor, Actor* apTarget, void* apGroup)
    {
        if (s_callbacks.combat && s_callbacks.combat(apActor))
            return false;
        return Real(apActor, apTarget, apGroup);
    }
};

struct CheckForNewPackage : Detour<39114>
{
    static bool Hook(void* apProcess, Actor* apActor, uint64_t aFlags)
    {
        if (s_callbacks.package && s_callbacks.package(apActor))
            return false;
        return Real(apProcess, apActor, aFlags);
    }
};

// ActorPackage::InitFromPackage (38959): every package put in a slot, a scene's package action (24244) too.
struct PutPackage : Detour<38959>
{
    static void Hook(ActorPackage* apSlot, TESPackage* apPackage, TESObjectREFR* apTarget, Actor* apActor)
    {
        if (apPackage && s_callbacks.refusePackage && s_callbacks.refusePackage(apActor, apSlot, apPackage))
            return;
        Real(apSlot, apPackage, apTarget, apActor);
    }
};

struct Regenerate : Detour<38459>
{
    static void Hook(Actor* apActor, int32_t aValue, float aDelta)
    {
        if (!s_callbacks.regenerate || !s_callbacks.regenerate(apActor))
            Real(apActor, aValue, aDelta);
    }
};

struct ValueChanged : Detour<38470>
{
    static void Hook(Actor* apActor, uint32_t aValue, float aPrevious, float aDelta, Actor* apSource)
    {
        if (s_callbacks.value)
            s_callbacks.value(apActor, aValue);
        Real(apActor, aValue, aPrevious, aDelta, apSource);
    }
};

struct Resurrect : Detour<37321>
{
    static void Hook(Actor* apActor, bool aReset)
    {
        if (s_callbacks.resurrect)
            return s_callbacks.resurrect(apActor, aReset, Real);
        Real(apActor, aReset);
    }
};

struct FinishReanimate : Detour<38820>
{
    static void Hook(Actor* apActor)
    {
        if (s_callbacks.reanimate)
            return s_callbacks.reanimate(apActor, Real);
        Real(apActor);
    }
};

void FactionsChanged(const Actor* apActor)
{
    if (s_callbacks.factions)
        s_callbacks.factions(apActor);
}

struct SetFactionRank : Detour<37677>
{
    static void Hook(Actor* apActor, const TESFaction* apFaction, int8_t aRank)
    {
        Real(apActor, apFaction, aRank);
        FactionsChanged(apActor);
    }
};

struct AddToFaction : Detour<37686>
{
    static uint64_t Hook(Actor* apActor, TESFaction* apFaction, int8_t aRank)
    {
        const auto result = Real(apActor, apFaction, aRank);
        FactionsChanged(apActor);
        return result;
    }
};

// RemoveFromFaction and SetCrimeFaction.
template <uint32_t Id> struct ChangeFaction : Detour<Id>
{
    static uint64_t Hook(Actor* apActor, TESFaction* apFaction)
    {
        const auto result = Detour<Id>::Real(apActor, apFaction);
        FactionsChanged(apActor);
        return result;
    }
};

struct ClearFactions : Detour<54735>
{
    static void Hook(BSScript::IVirtualMachine* apVm, uint32_t aStack, Actor* apActor)
    {
        Real(apVm, aStack, apActor);
        FactionsChanged(apActor);
    }
};

struct LoadModel : Detour<19727>
{
    static NiAVObject* Hook(TESObjectREFR* apReference, bool aBackground)
    {
        if (s_callbacks.refuseModel && s_callbacks.refuseModel(apReference))
            return nullptr;
        return Real(apReference, aBackground);
    }
};

template <uint32_t Id> struct CompleteModel : Detour<Id>
{
    static uint64_t Hook(QueuedReference* apJob)
    {
        const auto handle = apJob->refHandle;
        const auto result = Detour<Id>::Real(apJob);
        if (s_callbacks.loaded)
            s_callbacks.loaded(handle);
        return result;
    }
};

const void* s_deleteReturn{};

struct QueuePostRender : Detour<53955>
{
    static constexpr bool kRecorded = false;
    static bool Hook(void* apVM, GuestScripts::DelayFunctor** appJob)
    {
        // Only this caller passes a DeleteFunctor. It can run as soon as Real publishes it.
        if (s_callbacks.queueDelete && _ReturnAddress() == s_deleteReturn && appJob && *appJob)
        {
            const auto* job = reinterpret_cast<const DeleteFunctor*>(*appJob);
            s_callbacks.queueDelete(job, job->handle);
        }
        return PostScriptJob(apVM, appJob, &Real);
    }
};

struct RunDelete : Detour<56116>
{
    static BSScript::Variable* Hook(DeleteFunctor* apJob, BSScript::Variable* apResult)
    {
        const auto handle = apJob->handle;
        auto* result = Real(apJob, apResult);
        if (s_callbacks.finishDelete)
            s_callbacks.finishDelete(apJob, handle);
        return result;
    }
};

Initializer s_actors([] {
    s_deleteReturn = Engine::CallReturn(56154, SkyrimRuntime::DeleteQueueReturn, 53955);
    if (s_deleteReturn)
    {
        Install<QueuePostRender>();
        Install<RunDelete>();
        LockOrder::IgnoreFrames(EntryOf<RunDelete>());
    }
    else
        spdlog::error("Cannot verify ObjectReference.Delete. Hosting and joining are disabled.");
    Install<LoadModel>();
    Install<CompleteModel<13022>>();
    Install<CompleteModel<13023>>();
    LockOrder::IgnoreFrames(EntryOf<CompleteModel<13022>>());
    LockOrder::IgnoreFrames(EntryOf<CompleteModel<13023>>());
    Install<ReadLevel>();
    Install<ReadScene>();
    Install<ReadPackage>();
    Install<ClearCachedName>();
    Install<UpdateAI>();
    Install<ApplyMovement>();
    if constexpr (SkyrimRuntime::PhysicsSites)
        Install<PlaceFeet>();
    Install<CompareFilterInfo>();
    Install<StartCombat>();
    Install<CheckForNewPackage>();
    Install<PutPackage>();
    Install<Regenerate>();
    Install<ValueChanged>();
    Install<Resurrect>();
    Install<FinishReanimate>();
    Install<SetFactionRank>();
    Install<AddToFaction>();
    Install<ChangeFaction<37688>>();
    Install<ChangeFaction<37381>>();
    Install<ClearFactions>();
    LockOrder::IgnoreFrames(EntryOf<Regenerate>());
    LockOrder::IgnoreFrames(EntryOf<ValueChanged>());
    // Skyrim runs these jobs for every actor. Their Real calls are engine work.
    // Work we initiate still has a separate callback and native adapter frame.
    LockOrder::IgnoreFrames(EntryOf<UpdateAI>());
    LockOrder::IgnoreFrames(EntryOf<ApplyMovement>());
    LockOrder::IgnoreFrames(EntryOf<PlaceFeet>());
    LockOrder::IgnoreFrames(EntryOf<CheckForNewPackage>());
    LockOrder::IgnoreFrames(EntryOf<PutPackage>());
});
} // namespace

bool DeleteQueueReady() noexcept
{
    return s_deleteReturn && QueuePostRender::Installed() && RunDelete::Installed();
}

void SetActorCallbacks(ActorCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}
} // namespace Hooks
