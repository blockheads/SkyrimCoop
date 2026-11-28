#include <ActionClips.h>

#include <animation/HeldClipLoads.h>
#include <animation/NextClipLoad.h>
#include <core/MainLoopTasks.h>

#include <AI/AIProcess.h>
#include <Actor.h>
#include <Misc/BSFixedString.h>
#include <Misc/MiddleProcess.h>
#include <Forms/TESForm.h>
#include <memory>
#include <utility>

namespace
{
using TReleaseSet = void(AnimationClipSet*, bool);
using TAssignCallback = void*(void**, void*);

// A copy's movement idle sets (kind 47): its owner's selector holds its own; a copy runs no movement AI.
struct MovementSet
{
    AnimationClipSet Set{};
};
// The engine's spin lock, as the queue takes it (63997).
struct HeldLock
{
    BSRecursiveLock Lock{};
    void lock() { Lock.Lock(); }
    void unlock() { Lock.Unlock(); }
};
HeldClipLoads<MovementSet, HeldLock> s_movement;

void Release(AnimationClipSet& aSet)
{
    POINTER_SKYRIMSE(TReleaseSet, ReleaseSet, 38275);
    if (aSet.size)
        ReleaseSet(&aSet, true);
}

// A load's callback reference, by its count (39731): the queue keeps only the pointer (63968 +0x40).
void ReleaseCallback(void* apCallback)
{
    POINTER_SKYRIMSE(TAssignCallback, AssignCallback, 39731);
    AssignCallback(&apCallback, nullptr);
}

// IAnimationSetCallbackFunctor: the engine holds it by its count and calls Loaded on the loader's side.
struct ClipsLoaded
{
    ClipsLoaded(AIProcess* apProcess, uint32_t aFormId, std::shared_ptr<std::atomic<bool>> aDone, uint32_t aNumber = 0) noexcept
        : m_pProcess(apProcess)
        , m_formId(aFormId)
        , m_number(aNumber)
        , m_done(std::move(aDone))
    {
    }
    virtual ~ClipsLoaded() = default;
    virtual void Loaded(uint32_t aKind, AnimationClipSet* apSet);

    volatile LONG m_refCount{0}; // 08
    AIProcess* m_pProcess;
    uint32_t m_formId;
    uint32_t m_number; // a movement set's load, in its holder (HeldClipLoads)
    std::shared_ptr<std::atomic<bool>> m_done;
    NextClipLoad m_next; // an instant set's: asked for while this load is queued, under the process's animationLock
};

// The instant set's callback while its load may be queued (+0x80 set): ours clears +0x80 as it reports, the engine's
// InstantInteractionCallback (39689) leaves it to 39798. Null: the slot is free to replace.
struct InstantSlot
{
    ClipsLoaded* pOurs = nullptr;
    bool Busy = false;
};
InstantSlot Instant(const MiddleProcess& acMiddle) noexcept
{
    static const ClipsLoaded s_ours(nullptr, 0, nullptr);
    auto* pCallback = static_cast<ClipsLoaded*>(acMiddle.instantClipsLoaded);
    if (!pCallback || !acMiddle.animationSets->instantLoad)
        return {};
    const bool cOurs = *reinterpret_cast<void* const*>(pCallback) == *reinterpret_cast<const void* const*>(&s_ours);
    return {cOurs ? pCallback : nullptr, true};
}

void ClipsLoaded::Loaded(uint32_t aKind, AnimationClipSet* apSet)
{
    using TKeepSet = void(AIProcess*, uint32_t, AnimationClipSet*);
    POINTER_SKYRIMSE(TKeepSet, KeepSet, 40055);
    POINTER_SKYRIMSE(TReleaseSet, ReleaseSet, 38275);

    if (aKind == ActionClips::kMovement)
    {
        // Kept as 40055 keeps a process's: the set's contents swapped in, the old ones released.
        s_movement.Loaded(m_formId, m_number, [apSet](MovementSet& aHeld) {
            std::swap(aHeld.Set.data, apSet->data);
            std::swap(aHeld.Set.capacity, apSet->capacity);
            std::swap(aHeld.Set.size, apSet->size);
        });
        if (apSet->size)
            ReleaseSet(apSet, true);
        m_done->store(true, std::memory_order_release);
        return;
    }
    // Under the load's lock (63997 takes the process's animationLock first).
    const auto cNext = aKind == ActionClips::kInstant ? m_next.Take() : std::nullopt;
    if (!cNext)
        KeepSet(m_pProcess, aKind, apSet);
    if (apSet->size)
        ReleaseSet(apSet, true);
    auto* pSets = m_pProcess->middleProcess->animationSets;
    (aKind == ActionClips::kInstant ? pSets->instantLoad : pSets->actionLoad) = nullptr;
    m_done->store(true, std::memory_order_release);
    // A later idle's request waited for this load: made between frames (no load is made under 63997's locks).
    if (cNext)
        MainLoopTasks::Queue([cFormId = m_formId, cNext = *cNext] {
            auto* pActor = Cast<Actor>(TESForm::GetById(cFormId));
            if (!pActor || !ActionClips::Request(*pActor, cNext.first.c_str(), ActionClips::kInstant, cNext.second))
                cNext.second->store(true, std::memory_order_release);
        });
}
} // namespace

namespace ActionClips
{
std::shared_ptr<std::atomic<bool>> Request(Actor& aActor, const char* acEvent, Set aSet, std::shared_ptr<std::atomic<bool>> aDone) noexcept
{
    using TCancel = void(AIProcess*);
    using TAssign = void*(void**, ClipsLoaded*);
    using TLoad = void*(BSFixedString*, Actor*, uint32_t, uint32_t, ClipsLoaded*, BSRecursiveLock*, bool);
    POINTER_SKYRIMSE(TCancel, CancelLoad, 39258);
    POINTER_SKYRIMSE(TAssign, AssignHighCallback, 39732);
    POINTER_SKYRIMSE(TAssign, AssignMiddleCallback, 39731);
    POINTER_SKYRIMSE(TLoad, LoadEventClips, 43621);

    AIProcess* pProcess = aActor.currentProcess;
    if (!pProcess || !pProcess->middleProcess || !pProcess->highProcess || !pProcess->middleProcess->animationSets || !acEvent || !*acEvent)
        return nullptr;

    auto* pMiddle = pProcess->middleProcess;
    auto* pHigh = pProcess->highProcess;
    // The action's load replaces one under way (39625); an instant interaction's waits for it (below).
    if (aSet == kAction)
        CancelLoad(pProcess);
    auto done = aDone ? std::move(aDone) : std::make_shared<std::atomic<bool>>(false);
    BSFixedString event(acEvent);
    void* pLoad = nullptr;
    if (aSet == kMovement)
    {
        // Its holder's lock and callback, not the copy's: a queued load takes the lock and calls back (63997).
        pLoad = s_movement.Request(
            aActor.formID, [](uint32_t aFormId) { return !TESForm::GetById(aFormId); },
            [&](uint32_t aNumber) {
                void* pCallback = nullptr;
                AssignMiddleCallback(&pCallback, new ClipsLoaded(pProcess, aActor.formID, done, aNumber));
                return pCallback;
            },
            [&](auto& aHolder, void* apCallback) {
                return LoadEventClips(&event, &aActor, aSet, 1, static_cast<ClipsLoaded*>(apCallback), &aHolder.LoadLock.Lock, true);
            },
            &ReleaseCallback, [](MovementSet& aHeld) { Release(aHeld.Set); });
    }
    else
    {
        BSScopedLock<BSRecursiveLock> _{pMiddle->animationLock};
        // Its slot is not replaced while its load is queued, as 39291 never does: the queue holds no reference.
        if (const auto cSlot = aSet == kInstant ? Instant(*pMiddle) : InstantSlot{}; cSlot.Busy)
        {
            // Ours: the newest request goes once it reports. The engine's own: refused, as 39291 refuses.
            if (cSlot.pOurs)
                cSlot.pOurs->m_next.Wait(acEvent, done);
            event.Release();
            return cSlot.pOurs ? done : nullptr;
        }
        // The last interaction's set goes first, as 39798 lets it before 39291 loads again: with a set kept, 39798
        // releases it instead of cancelling the load, and frees the callback that load names.
        if (aSet == kInstant && pMiddle->animationSets->instantSet.size)
            Release(pMiddle->animationSets->instantSet);
        void** ppCallback = aSet == kInstant ? &pMiddle->instantClipsLoaded : &pHigh->actionClipsLoaded;
        const auto cAssign = aSet == kInstant ? AssignMiddleCallback.Get() : AssignHighCallback.Get();
        cAssign(ppCallback, new ClipsLoaded(pProcess, aActor.formID, done));
        // Its flags as the engine's own loads pass them: the action's 1 (2 for the player), an instant one's 5.
        pLoad = LoadEventClips(&event, &aActor, aSet, aSet == kInstant ? 5 : 1, static_cast<ClipsLoaded*>(*ppCallback), &pMiddle->animationLock, true);
        (aSet == kInstant ? pMiddle->animationSets->instantLoad : pMiddle->animationSets->actionLoad) = pLoad;
        if (!pLoad)
            cAssign(ppCallback, nullptr);
    }
    event.Release();
    return pLoad ? done : nullptr;
}
} // namespace ActionClips
