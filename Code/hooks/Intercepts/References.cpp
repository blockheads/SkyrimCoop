#include <CallSites.h>
#include <BSCore/LockOrder.h>
#include <Functions/Forms.h>
#include <Functions/Papyrus.h>
#include <Functions/References.h>
#include <Functions/SaveLoad.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Objects.h>
#if COOP_TEST_HARNESS
#include <Intercepts/Observers.h>
#endif
#include <RuntimeVersion.h>
#include <ScopedSet.h>
#include <VersionDb.h>
#include <intrin.h>
#include <spdlog/spdlog.h>

namespace Hooks
{
namespace
{
ReferenceCallbacks s_refs{};

struct FinishAliases : Detour<12728>
{
    static void Hook(ExtraAliasInstanceArray* apArray, void* apRef)
    {
        AliasWalk walk;
        const bool active = s_refs.beginAliases != nullptr;
        if (active)
            s_refs.beginAliases(apArray, walk);
        Real(apArray, apRef);
        if (active && s_refs.endAliases)
            s_refs.endAliases(apArray, walk);
    }
};

struct RemoveAlias : Detour<12047>
{
    static void Hook(ExtraDataList* apList, void* apAlias)
    {
        if (!s_refs.removeAlias || !s_refs.removeAlias(apList, apAlias))
            Real(apList, apAlias);
    }
};

struct AddChange : Detour<14607>
{
    static constexpr bool kRecorded = false;
    static bool Hook(TESForm* apForm, uint32_t aFlags)
    {
        const auto result = Real(apForm, aFlags);
        if (s_refs.changed)
            s_refs.changed(apForm, aFlags, result);
#if COOP_TEST_HARNESS
        if (const auto observe = g_changeObserver.load())
            observe(apForm, aFlags, false, result);
#endif
        return result;
    }
};

struct ForcedChange : Detour<14608>
{
    static constexpr bool kRecorded = false;
    static uint64_t Hook(TESForm* apForm, uint32_t aFlags)
    {
        const auto result = Real(apForm, aFlags);
        const bool recorded = (result & 0xff) != 0;
        if (s_refs.changed)
            s_refs.changed(apForm, aFlags, recorded);
#if COOP_TEST_HARNESS
        if (const auto observe = g_changeObserver.load())
            observe(apForm, aFlags, true, recorded);
#endif
        return result;
    }
};

struct RemoveFlags : Detour<35511>
{
    static constexpr bool kRecorded = false;
    static bool Hook(void* apMap, uint32_t aForm, uint32_t aFlags)
    {
        const auto result = Real(apMap, aForm, aFlags);
        if (s_refs.removed)
            s_refs.removed(aForm, aFlags);
        return result;
    }
};

struct Moved : Detour<56626>
{
    static void Hook(TESObjectREFR* apRef, const uint32_t& aTarget, TESObjectCELL* apCell, TESWorldSpace* apWorld,
                     const NiPoint3& aPoint, const NiPoint3& aAngle)
    {
        Real(apRef, aTarget, apCell, apWorld, aPoint, aAngle);
        if (s_refs.moved)
            s_refs.moved(apRef, {}, false);
    }
};

template <uint32_t Id> struct Axis : Detour<Id>
{
    static void Hook(TESObjectREFR* apRef, char aAxis, float aValue)
    {
        Detour<Id>::Real(apRef, aAxis, aValue);
        if (s_refs.moved)
            s_refs.moved(apRef, aAxis, false);
    }
};

thread_local bool t_followingNode{};

struct SetAngle : Detour<19786>
{
    static constexpr bool kRecorded = false;
    static void Hook(TESObjectREFR* apRef, const NiPoint3& aAngle)
    {
        Real(apRef, aAngle);
        if (s_refs.moved)
            s_refs.moved(apRef, {}, t_followingNode);
    }
};

// Every frame a body with the notify flag moves its node (78382): the engine copies the node to its reference.
struct FollowNode : Detour<19826>
{
    static constexpr bool kRecorded = false;
    static void Hook(bhkNiCollisionObject* apObject, uint32_t aChanged)
    {
        const auto follow = s_refs.followNode;
        if (follow)
            follow(apObject, true);
        {
            const ScopedSet scope(t_followingNode, true);
            Real(apObject, aChanged);
        }
        if (follow)
            follow(apObject, false);
    }
};

const void* s_explosionReturn{};

struct Created : Detour<13723>
{
    static uint32_t& Hook(ModManager* apData, uint32_t& aHandle, TESForm* apBase, NiPoint3* apPoint, NiPoint3* apAngle,
                          TESObjectCELL* apCell, TESWorldSpace* apWorld, Actor* apActor, uintptr_t a9, uintptr_t a10,
                          char aPersist, char a12)
    {
        auto& result =
            Real(apData, aHandle, apBase, apPoint, apAngle, apCell, apWorld, apActor, a9, a10, aPersist, a12);
        const bool child = _ReturnAddress() == s_explosionReturn;
        if (s_refs.created)
            s_refs.created(result, child);
        if (s_refs.blast && !child && apBase && apBase->formType == FormType::Explosion)
            s_refs.blast(apBase, apPoint, apCell, apWorld);
        return result;
    }
};

Initializer s_referenceHooks([] {
    Install<FinishAliases>();
    Install<RemoveAlias>();
    // The forwarding frames also appear when Skyrim walks a list without our intervention.
    LockOrder::IgnoreFrames(EntryOf<FinishAliases>());
    LockOrder::IgnoreFrames(EntryOf<RemoveAlias>());
    Install<AddChange>();
    Install<ForcedChange>();
    Install<RemoveFlags>();
    Install<Moved>();
    LockOrder::IgnoreFrames(EntryOf<Moved>());
    Install<Axis<22053>>();
    Install<Axis<22054>>();
    Install<SetAngle>();
    Install<FollowNode>();
    s_explosionReturn = Engine::CallReturn(43830, SkyrimRuntime::ExplosionPlacementReturn, 13723);
    if (s_explosionReturn)
    {
        Install<Created>();
        LockOrder::IgnoreFrames(EntryOf<Created>());
    }
    else
        spdlog::warn("Skipping placement notifications from 13723. Cannot distinguish explosion children.");
});
} // namespace

void SetReferenceCallbacks(ReferenceCallbacks aCallbacks)
{
    s_refs = aCallbacks;
}
} // namespace Hooks
