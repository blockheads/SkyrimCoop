#include <BSCore/LockOrder.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Functions/Havok.h>
#include <Functions/References.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Intercepts/Actors.h>
#include <QueuedReference.h>

namespace Hooks
{
namespace
{
ActorCallbacks s_callbacks{};

struct ReadLevel : Detour<37334>
{
    static uint16_t Hook(const Actor* apActor)
    {
        const auto level = s_callbacks.level ? s_callbacks.level(apActor) : 0;
        return level ? static_cast<uint16_t>(level) : Real(apActor);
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

struct CompareFilterInfo : Detour<78553>
{
    // Called on every collision filter query, including parallel Havok jobs.
    static constexpr bool kRecorded = false;
    static bool Hook(void* apFilter, uint32_t aFirst, uint32_t aSecond)
    {
        if (s_callbacks.passThrough && s_callbacks.passThrough(aFirst, aSecond))
            return false;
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

struct DoDamage : Detour<37335>
{
    static bool Hook(Actor* apActor, float aDamage, Actor* apHitter, bool aNoDifficulty)
    {
        if (s_callbacks.damage && s_callbacks.damage(apActor))
            return false;
        return Real(apActor, aDamage, apHitter, aNoDifficulty);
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

Initializer s_actors([] {
    Install<LoadModel>();
    Install<CompleteModel<13022>>();
    Install<CompleteModel<13023>>();
    LockOrder::IgnoreFrames(EntryOf<CompleteModel<13022>>());
    LockOrder::IgnoreFrames(EntryOf<CompleteModel<13023>>());
    Install<ReadLevel>();
    Install<UpdateAI>();
    Install<ApplyMovement>();
    Install<CompareFilterInfo>();
    Install<StartCombat>();
    Install<CheckForNewPackage>();
    Install<DoDamage>();
    Install<Regenerate>();
    Install<ValueChanged>();
    LockOrder::IgnoreFrames(EntryOf<Regenerate>());
    LockOrder::IgnoreFrames(EntryOf<ValueChanged>());
    // Skyrim runs these jobs for every actor. Their Real calls are engine work.
    // Work we initiate still has a separate callback and native adapter frame.
    LockOrder::IgnoreFrames(EntryOf<UpdateAI>());
    LockOrder::IgnoreFrames(EntryOf<ApplyMovement>());
    LockOrder::IgnoreFrames(EntryOf<CheckForNewPackage>());
});
} // namespace

void SetActorCallbacks(ActorCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}
} // namespace Hooks
