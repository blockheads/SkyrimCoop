#include <Functions/Actor.h>
#include <Functions/Core.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Intercepts/Objects.h>

namespace Hooks
{
namespace
{
ObjectCallbacks s_objects{};

struct ActivateReference : Detour<19796>
{
    static bool Hook(TESObjectREFR* apRef, TESObjectREFR* apSource, uint8_t aFlag, TESBoundObject* apObject,
                     int32_t aCount, char aDefault)
    {
        return s_objects.activate ? s_objects.activate(apRef, apSource, aFlag, apObject, aCount, aDefault, &Real)
                                  : Real(apRef, apSource, aFlag, apObject, aCount, aDefault);
    }
};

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

struct OpenState : Detour<14287>
{
    static bool Hook(TESObjectREFR* apRef, bool aOpen, bool aSnap)
    {
        const auto result = Real(apRef, aOpen, aSnap);
        if (result && s_objects.open)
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
        const auto result = Real(apVm, aStack, apRef, apName);
        if (result && s_objects.animation)
            s_objects.animation(apRef, apName);
        return result;
    }
};

struct PlayAnimationAndWait : Detour<56206>
{
    static bool Hook(void* apVm, uint32_t aStack, TESObjectREFR* apRef, BSFixedString* apName, BSFixedString* apEnd)
    {
        const auto result = Real(apVm, aStack, apRef, apName, apEnd);
        if (result && s_objects.animation)
            s_objects.animation(apRef, apName);
        return result;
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
    Install<ActivateReference>();
    Install<Unlock>();
    Install<LockChange>();
    Install<OpenState>();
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

void SetObjectCallbacks(ObjectCallbacks aCallbacks)
{
    s_objects = aCallbacks;
}
} // namespace Hooks
