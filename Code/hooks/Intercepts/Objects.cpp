#include <CallSites.h>
#include <DirectCall.h>
#include <Events.h>
#include <Events/EventDispatcher.h>
#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <HookSwitch.h>
#include <Hooks/Initializer.h>
#include <Hooks/Memory.h>
#include <Hooks/Detour.h>
#include <Intercepts/Objects.h>
#include <ObjectAnimationCall.h>
#include <RuntimeVersion.h>
#include <VersionDb.h>
#include <intrin.h>
#include <spdlog/spdlog.h>

namespace Hooks
{
namespace
{
ObjectCallbacks s_objects{};
bool s_watching{};

struct Loaded final : BSTEventSink<TESCellFullyLoadedEvent>
{
    BSTEventResult OnEvent(const TESCellFullyLoadedEvent* apEvent,
                           const EventDispatcher<TESCellFullyLoadedEvent>*) override
    {
        if (apEvent && apEvent->cell && s_objects.loaded)
            s_objects.loaded(apEvent->cell);
        return BSTEventResult::kOk;
    }
} s_loaded;

Engine::SignatureOf<41003>* s_choice{};
Engine::SignatureOf<19796>* s_pick{};

bool Choice(uint32_t* apHandle)
{
    if (apHandle && s_objects.choice && s_objects.choice(*apHandle))
        return true;
    return s_choice(apHandle);
}

void InstallPickChoice(const uint8_t* apPick)
{
    ENGINE_FUNCTION(choice, 41003);
    if (const auto* site =
            DirectCall::Match(apPick, SkyrimRuntime::PickChoiceCall, reinterpret_cast<uintptr_t>(choice.Get())))
        SwapCall(site, s_choice, &Choice);
    else
        spdlog::warn("Changed perk choice call in 40548. Keeping native choices.");
}

void InstallPress()
{
    const HookGate gate(__FILE__);
    if (PatchesSuppressed() || !SkyrimRuntime::PickActivateCall)
        return;
    const VersionDbPtr<uint8_t> pick(40548);
    InstallPickChoice(pick.Get());
    ENGINE_FUNCTION(activate, 19796);
    if (const auto* site =
            DirectCall::Match(pick.Get(), SkyrimRuntime::PickActivateCall, reinterpret_cast<uintptr_t>(activate.Get())))
        SwapCall(site, s_pick, &PressReference);
    else
        spdlog::warn("ActivatePickRef no longer calls ActivateRef at the verified site. Keeping native activation.");
}

struct Unlock : Detour<51968>
{
    static void Hook(void* apMenu)
    {
        if (s_objects.pick)
            s_objects.pick(apMenu, &Real);
        else
            Real(apMenu);
    }
};

struct LockChange : Detour<19512>
{
    static void Hook(TESObjectREFR* apRef)
    {
        Real(apRef);
        if (s_objects.lock)
            s_objects.lock(apRef);
    }
};

const void* s_loadOpenReturn{};

struct OpenState : Detour<14287>
{
    static bool Hook(TESObjectREFR* apRef, bool aOpen, bool aSnap)
    {
        const auto result = Real(apRef, aOpen, aSnap);
        // 19757 is posing a newly loaded model. Its nested 14297 still finishes the snap.
        if (result && s_objects.open && _ReturnAddress() != s_loadOpenReturn)
            s_objects.open(apRef, aOpen);
        return result;
    }
};

struct OpenSequence : Detour<14297>
{
    static void Hook(TESObjectREFR* apRef, void* apManager, NiControllerSequence* apTo, NiControllerSequence* apFrom,
                     bool aSnap)
    {
        Real(apRef, apManager, apTo, apFrom, aSnap);
        if (aSnap && s_objects.snap)
            s_objects.snap(apRef, apTo);
    }
};

struct PlayAnimation : Detour<56205>
{
    static bool Hook(void* apVm, uint32_t aStack, TESObjectREFR* apRef, BSFixedString* apName)
    {
        if (!s_objects.animation)
            return Real(apVm, aStack, apRef, apName);
        return Coop::RunScriptAnimation(
            apName, [&] { return Real(apVm, aStack, apRef, apName); },
            [&](std::string_view aName) { s_objects.animation(apRef, aName); });
    }
};

struct PlayAnimationAndWait : Detour<56206>
{
    static bool Hook(void* apVm, uint32_t aStack, TESObjectREFR* apRef, BSFixedString* apName, BSFixedString* apEnd)
    {
        if (!s_objects.animation)
            return Real(apVm, aStack, apRef, apName, apEnd);
        return Coop::RunScriptAnimation(
            apName, [&] { return Real(apVm, aStack, apRef, apName, apEnd); },
            [&](std::string_view aName) { s_objects.animation(apRef, aName); });
    }
};

struct IsFadedIn : Detour<19384>
{
    static constexpr bool kRecorded = false;
    static bool Hook(const void* apNode)
    {
        return Real(apNode) || (s_objects.held && s_objects.held(apNode));
    }
};

struct DamageObject : Detour<19526>
{
    static void Hook(TESObjectREFR* apRef, float aDamage, bool aAllowDestroyed)
    {
        if (s_objects.damage)
            s_objects.damage(apRef, aDamage, aAllowDestroyed, &Real);
        else
            Real(apRef, aDamage, aAllowDestroyed);
    }
};

struct ClearDestruction : Detour<14181>
{
    static void Hook(TESObjectREFR* apRef)
    {
        Real(apRef);
        if (s_objects.repair)
            s_objects.repair(apRef);
    }
};

struct TrapContact : Detour<53999>
{
    static uint32_t Hook(void* apSink, const TESTrapHitEvent* apEvent, void* apSource)
    {
        if (s_objects.contact && s_objects.contact(apEvent))
            return 0;
        return Real(apSink, apEvent, apSource);
    }
};

struct TrapHit : Detour<37509>
{
    static void Hook(Actor* apActor, TrapData& aData)
    {
        if (!s_objects.hit || !s_objects.hit(apActor, aData))
            Real(apActor, aData);
    }
};

Initializer s_objectHooks([] {
    InstallPress();
    Install<Unlock>();
    Install<LockChange>();
    s_loadOpenReturn = Engine::CallReturn(19757, SkyrimRuntime::LoadOpenReturn, 14287);
    if (s_loadOpenReturn)
        Install<OpenState>();
    else
        spdlog::warn("Skipping open state notifications. Cannot distinguish model loads from live changes.");
    Install<OpenSequence>();
    Install<PlayAnimation>();
    Install<PlayAnimationAndWait>();
    Install<IsFadedIn>();
    Install<DamageObject>();
    Install<ClearDestruction>();
    Install<TrapContact>();
    Install<TrapHit>();
});
} // namespace

bool PressReference(TESObjectREFR* apRef, TESObjectREFR* apSource, uint8_t aFlag, TESBoundObject* apObject,
                    int32_t aCount, char aDefault)
{
    ENGINE_FUNCTION(activate, 19796);
    if (!s_pick)
        return activate(apRef, apSource, aFlag, apObject, aCount, aDefault);
    if (s_objects.activate)
        return s_objects.activate(apRef, apSource, aFlag, apObject, aCount, aDefault, s_pick);
    return s_pick(apRef, apSource, aFlag, apObject, aCount, aDefault);
}

void WatchCells(bool aOn)
{
    if (s_watching == aOn)
        return;
    if (auto* events = EventDispatcherManager::Get())
    {
        if (aOn)
            events->cellFullyLoadedEvent.RegisterSink(&s_loaded);
        else
            events->cellFullyLoadedEvent.UnRegisterSink(&s_loaded);
        s_watching = aOn;
    }
}

void SetObjectCallbacks(ObjectCallbacks aCallbacks)
{
    s_objects = aCallbacks;
}
} // namespace Hooks
