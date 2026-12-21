#include <BSCore/LockOrder.h>
#include <DirectCall.h>
#include <Functions/References.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Memory.h>
#include <Hooks/Detour.h>
#include <Intercepts/Followers.h>
#include <RuntimeVersion.h>
#include <ScopedSet.h>
#include <VersionDb.h>
#include <spdlog/spdlog.h>

namespace Hooks
{
namespace
{
FollowerCallbacks s_calls{};
thread_local bool s_follow{};
thread_local Actor* s_updating{};
Engine::SignatureOf<24917>* s_sneak{};

struct Teammate : Detour<37717>
{
    static void Hook(Actor* apActor, bool aSet, bool aFavor)
    {
        Real(apActor, aSet, aFavor);
        if (s_calls.teammate)
            s_calls.teammate(apActor, aSet);
    }
};

struct BaseValue : Detour<38465>
{
    static constexpr bool kRecorded = false;
    static void Hook(ActorValueOwner* apOwner, uint32_t aValue, float aAmount)
    {
        Real(apOwner, aValue, aAmount);
        if (s_calls.value)
            s_calls.value(apOwner, aValue, aAmount);
    }
};

struct FollowStart : Detour<28622>
{
    static constexpr bool kRecorded = false;
    static char Hook(void* apProcedure, void* apContext)
    {
        const ScopedSet scope(s_follow, true);
        return Real(apProcedure, apContext);
    }
};

struct Resolve : Detour<29846>
{
    static constexpr bool kRecorded = false;
    static uint32_t* Hook(PackageTarget* apTarget, uint32_t* apOut, PackageContext* apContext)
    {
        auto* result = Real(apTarget, apOut, apContext);
        if (s_follow && s_calls.target)
            s_calls.target(apTarget, apOut, apContext);
        return result;
    }
};

struct ActorUpdate : Detour<37348>
{
    static constexpr bool kRecorded = false;
    static void Hook(Actor* apActor, float aDelta)
    {
        const ScopedSet scope(s_updating, apActor);
        Real(apActor, aDelta);
    }
};

bool Sneaking(const Actor* apPlayer)
{
    const bool result = s_sneak(apPlayer);
    return s_updating && s_calls.sneak ? s_calls.sneak(s_updating, result) : result;
}

struct OpenInventory : Detour<51140>
{
    static void Hook(TESObjectREFR* apRef, int32_t aMode)
    {
        if (!s_calls.otherPlayer || !s_calls.otherPlayer(apRef))
            Real(apRef, aMode);
    }
};

Initializer s_followers([] {
    const HookGate gate(__FILE__);
    Install<Teammate>();
    Install<BaseValue>();
    Install<FollowStart>();
    Install<Resolve>();
    LockOrder::IgnoreFrames(EntryOf<Resolve>());
    Install<OpenInventory>();
    if (PatchesSuppressed() || !SkyrimRuntime::TeammateSneakCall)
        return;
    const VersionDbPtr<uint8_t> update(37348);
    ENGINE_FUNCTION(sneak, 24917);
    const auto* site =
        DirectCall::Match(update.Get(), SkyrimRuntime::TeammateSneakCall, reinterpret_cast<uintptr_t>(sneak.Get()));
    if (!site)
    {
        spdlog::warn("Unrecognised teammate sneak call. Keeping native sneak.");
        return;
    }
    Install<ActorUpdate>();
    SwapCall(site, s_sneak, &Sneaking);
});
} // namespace

void SetFollowerCallbacks(FollowerCallbacks aCalls)
{
    s_calls = aCalls;
}
} // namespace Hooks
