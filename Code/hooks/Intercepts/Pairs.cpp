#include <BSCore/LockOrder.h>
#include <CallSites.h>
#include <Havok/bhkCollision.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Death.h>
#include <Intercepts/Combat.h>
#include <Intercepts/Pairs.h>
#include <intrin.h>
#include <spdlog/spdlog.h>

namespace Hooks
{
namespace
{
PairCallbacks s_callbacks{};

const void* s_member{};
const void* s_remove{};
const void* s_sweep{};
const void* s_clip{};
const void* s_end{};
const void* s_push{};
const void* s_pop{};
const void* s_tryPop{};
const void* s_taskKill{};
const void* s_playerKill{};

struct PerformAction : Detour<38949>
{
    static uint8_t Hook(ActorMediator* apMediator, TESActionData* apData)
    {
        return s_callbacks.action ? s_callbacks.action(apMediator, apData, &Real) : Real(apMediator, apData);
    }
};

struct StartPair : Detour<32803>
{
    static int Hook(void* apManager, TESActionData* apData)
    {
        return s_callbacks.start ? s_callbacks.start(apManager, apData, &Real) : Real(apManager, apData);
    }
};

struct HitFrame : Detour<42828>
{
    static bool Hook(void* apHandler, Actor* apActor, const BSFixedString* apEvent)
    {
        if (s_callbacks.hit)
            s_callbacks.hit(apActor);
        return Real(apHandler, apActor, apEvent);
    }
};

struct AddParticipant : Detour<32782>
{
    static bool Hook(BGSSynchronizedAnimationInstance* apScene, const uint32_t* apHandle, const BSFixedString* apName)
    {
        const bool added = Real(apScene, apHandle, apName);
        if (added && s_callbacks.participant)
            s_callbacks.participant(apScene, *apHandle, apName);
        return added;
    }
};

struct HasParticipant : Detour<32784>
{
    static constexpr bool kRecorded = false;

    static bool Hook(BGSSynchronizedAnimationInstance* apScene, const uint32_t* apHandle)
    {
        const bool found = Real(apScene, apHandle);
        const auto* caller = _ReturnAddress();
        if (found && s_callbacks.member && (caller == s_member || caller == s_remove))
            return s_callbacks.member(apScene, *apHandle, caller == s_remove);
        return found;
    }
};

struct LayoutParticipants : Detour<32792>
{
    static bool Hook(BGSSynchronizedAnimationInstance* apScene)
    {
        return s_callbacks.layout ? s_callbacks.layout(apScene, &Real) : Real(apScene);
    }
};

struct TryMoveTo : Detour<78260>
{
    static bool Hook(bhkCharacterController* apController, const void* apPoint, void* apArgument, bool aDepth)
    {
        const bool clear = Real(apController, apPoint, apArgument, aDepth);
        if (s_callbacks.sweep && _ReturnAddress() == s_sweep)
            return s_callbacks.sweep(apController, apPoint, clear);
        return clear;
    }
};

struct Activate : Detour<32796>
{
    static void Hook(BGSSynchronizedAnimationInstance* apScene)
    {
        if (s_callbacks.activate)
            s_callbacks.activate(apScene);
        Real(apScene);
    }
};

struct Deactivate : Detour<32797>
{
    static void Hook(BGSSynchronizedAnimationInstance* apScene)
    {
        if (s_callbacks.deactivate)
            return s_callbacks.deactivate(apScene, &Real);
        Real(apScene);
    }
};

struct ContactPoint : Detour<63092>
{
    static constexpr bool kRecorded = false;

    static void Hook(BSRagdollContactListener* apListener, const hkpContactPointEvent* apEvent)
    {
        const bool before = apListener->triggered;
        Real(apListener, apEvent);
        if (!before && apListener->triggered && s_callbacks.contact &&
            s_callbacks.contact(apListener, apEvent, before, apListener->triggered))
            apListener->triggered = false;
    }
};

struct Hit : Detour<38586>
{
    static uint64_t Hook(TESObjectREFR* apRef, HitData* apHit)
    {
        if (s_callbacks.protect && s_callbacks.protect(apRef))
            return 0;
        return ProcessHit(apRef, apHit, &Real);
    }
};

struct QueueKill : Detour<37316>
{
    static void Hook(Actor* apVictim, Actor* apKiller, float aDamage, bool aFlag, bool aImmediate)
    {
        if (!s_callbacks.queue)
            return Real(apVictim, apKiller, aDamage, aFlag, aImmediate);
        const auto* caller = _ReturnAddress();
        auto source = QueueKillCaller::Other;
        if (caller == s_clip)
            source = QueueKillCaller::KillActor;
        else if (caller == s_end)
            source = QueueKillCaller::EndKillMove;
        s_callbacks.queue(apVictim, apKiller, aDamage, aFlag, aImmediate, source, &Real);
    }
};

struct Push : Detour<36993>
{
    static constexpr bool kRecorded = false;

    static void Hook(TaskQueueInterface* apQueue, const BSPackedTask* apTask)
    {
        if (s_callbacks.push && _ReturnAddress() == s_push)
            return s_callbacks.push(apQueue, apTask, &Real);
        Real(apQueue, apTask);
    }
};

struct Link : Detour<36772>
{
    static constexpr bool kRecorded = false;

    static bool Hook(BSPackedTaskQueue* apQueue, const BSPackedTask* apTask)
    {
        const bool linked = Real(apQueue, apTask);
        if (linked && s_callbacks.link && apTask->type == BSPackedTask::kKill)
            s_callbacks.link(apTask, apQueue->tail);
        return linked;
    }
};

struct Unlink : Detour<36770>
{
    static constexpr bool kRecorded = false;

    static bool Hook(BSPackedTaskQueue* apQueue, BSPackedTask* apTask)
    {
        const auto* node = apQueue->head;
        const bool popped = Real(apQueue, apTask);
        if (popped && s_callbacks.unlink && apTask->type == BSPackedTask::kKill)
        {
            const auto* caller = _ReturnAddress();
            s_callbacks.unlink(node, apTask, caller == s_pop || caller == s_tryPop);
        }
        return popped;
    }
};

struct Dispatch : Detour<36991>
{
    static constexpr bool kRecorded = false;

    static void Hook(const BSPackedTask* apTask)
    {
        if (s_callbacks.dispatch && apTask->type == BSPackedTask::kKill)
            return s_callbacks.dispatch(apTask, &Kill);
        Real(apTask);
    }

  private:
    static void Kill(const BSPackedTask* apTask)
    {
        const LockOrder::ChangedCall mark;
        Real(apTask);
    }
};

template <uint32_t Id> struct KillImpl : Detour<Id>
{
    static void Native(Actor* apVictim, Actor* apKiller, float aDamage, bool aFlag, bool aImmediate)
    {
        if constexpr (Id == 37896)
            Kill(Detour<Id>::Real, apVictim, apKiller, aDamage, aFlag, aImmediate);
        else
            Detour<Id>::Real(apVictim, apKiller, aDamage, aFlag, aImmediate);
    }

    static void Hook(Actor* apVictim, Actor* apKiller, float aDamage, bool aFlag, bool aImmediate)
    {
        if (!s_callbacks.kill)
            return Native(apVictim, apKiller, aDamage, aFlag, aImmediate);
        const auto* caller = _ReturnAddress();
        auto source = KillCaller::Other;
        if (caller == s_taskKill)
            source = KillCaller::Task;
        else if (caller == s_playerKill)
            source = KillCaller::Player;
        s_callbacks.kill(apVictim, apKiller, aDamage, aFlag, aImmediate, source, &Native);
        if constexpr (Id == 37896)
            AfterKill(apVictim, apKiller);
    }
};

bool VerifiedCallers() noexcept
{
    return s_member && s_remove && s_sweep && s_clip && s_end && s_push && s_pop && s_tryPop && s_taskKill &&
           s_playerKill;
}

// Queue hooks omit their breadcrumb names. Identify a failed detour by its address library ID.
template <class T> bool Installed() noexcept
{
    if (T::Installed())
        return true;
    spdlog::error("Missing pair hook at {}. Hosting and joining are disabled.", T::kId);
    return false;
}

Initializer s_pairs([] {
    if constexpr (!SkyrimRuntime::PairSites)
        return;
    using namespace SkyrimRuntime;
    s_member = Engine::CallReturn(32808, MemberReturn, 32784);
    s_remove = Engine::CallReturn(32809, RemoveReturn, 32784);
    s_sweep = Engine::CallReturn(32792, SweepReturn, 78260);
    s_clip = Engine::CallReturn(42838, KillActorReturn, 37316);
    s_end = Engine::CallReturn(38614, EndKillMoveReturn, 37316);
    s_push = Engine::CallReturn(36911, PushKillReturn, 36993);
    s_pop = Engine::VirtualReturn(36775, PopReturn, PopCall);
    s_tryPop = Engine::VirtualReturn(36799, TryPopReturn, TryPopCall);
    s_taskKill = Engine::VirtualReturn(36991, TaskKillReturn, TaskKillCall);
    s_playerKill = Engine::CallReturn(40733, PlayerKillReturn, 37896);
    if (!VerifiedCallers())
    {
        spdlog::error("Cannot verify the pair callers for hits and deaths. Hosting and joining are disabled.");
        return;
    }

    Install<PerformAction>();
    Install<StartPair>();
    Install<HitFrame>();
    Install<AddParticipant>();
    Install<HasParticipant>();
    Install<LayoutParticipants>();
    Install<TryMoveTo>();
    Install<Activate>();
    Install<Deactivate>();
    Install<ContactPoint>();
    Install<Hit>();
    Install<QueueKill>();
    Install<Push>();
    Install<Link>();
    Install<Unlink>();
    Install<Dispatch>();
    Install<KillImpl<40733>>();
    Install<KillImpl<37896>>();
    // A task other than a kill passes straight to 36991; a kill runs our callback, whose frames stay ours.
});
} // namespace

bool PairHooksReady() noexcept
{
    // Hit protection and kill attribution depend on the whole path from selection to task dispatch.
    return VerifiedCallers() && Installed<PerformAction>() && Installed<StartPair>() && Installed<HitFrame>() &&
           Installed<AddParticipant>() && Installed<HasParticipant>() && Installed<LayoutParticipants>() &&
           Installed<TryMoveTo>() && Installed<Activate>() && Installed<Deactivate>() && Installed<ContactPoint>() &&
           Installed<Hit>() && Installed<QueueKill>() && Installed<Push>() && Installed<Link>() && Installed<Unlink>() &&
           Installed<Dispatch>() && Installed<KillImpl<40733>>() && Installed<KillImpl<37896>>();
}

void SetPairCallbacks(PairCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}
} // namespace Hooks
