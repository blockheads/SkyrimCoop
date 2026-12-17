#include <BSCore/LockOrder.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Spatial.h>
#include <atomic>

namespace Hooks
{
namespace
{
std::atomic<const SpatialCalls*> s_calls;

struct Phase : Detour<24304>
{
    static constexpr bool kRecorded = false;
    static bool Hook(BGSScenePhase* apPhase, BGSScene* apScene, uint32_t aIndex)
    {
        if (const auto* calls = s_calls.load())
            return calls->phase(apPhase, apScene, aIndex, &Real);
        return Real(apPhase, apScene, aIndex);
    }
};

struct List : Detour<29889>
{
    static constexpr bool kRecorded = false;
    static bool Hook(const TESCondition* apList, ConditionCheckParams& aParams)
    {
        ConditionWalk walk;
        const auto* calls = s_calls.load();
        const bool tracking = calls && calls->beginList(apList, aParams, walk);
        const bool passed = Real(apList, aParams);
        return tracking ? calls->endList(apList, passed, walk) : passed;
    }
};

template <uint32_t Id> struct Command : Detour<Id>
{
    static constexpr bool kRecorded = false;
    static bool Hook(TESObjectREFR* apSubject, void* apFirst, void* apSecond, double* apResult)
    {
        if (const auto* calls = s_calls.load())
            return calls->command(apSubject, apFirst, apSecond, apResult, &Command::Real);
        return Command::Real(apSubject, apFirst, apSecond, apResult);
    }
};

struct SameLocation : Detour<21801>
{
    static constexpr bool kRecorded = false;
    static bool Hook(TESObjectREFR* apSubject, TESObjectREFR* apOther, void* apKeyword)
    {
        if (const auto* calls = s_calls.load())
            return calls->location(apSubject, apOther, apKeyword, &Real);
        return Real(apSubject, apOther, apKeyword);
    }
};

struct Poll : Detour<54037>
{
    static constexpr bool kRecorded = false;
    static uint64_t Hook(SkyrimVM* apVm)
    {
        if (const auto* calls = s_calls.load())
            return calls->poll(apVm, &Real);
        return Real(apVm);
    }
};

struct Check : Detour<53829>
{
    static constexpr bool kRecorded = false;
    static bool Hook(Actor* apViewer, TESObjectREFR* apTarget, bool& aUsed)
    {
        if (const auto* calls = s_calls.load())
            return calls->check(apViewer, apTarget, aUsed, &Real);
        return Real(apViewer, apTarget, aUsed);
    }
};

struct RegisterSight : Detour<53830>
{
    static constexpr bool kRecorded = false;
    static bool Hook(Actor* apViewer, TESObjectREFR* apTarget, BSScript::IVirtualMachine* apVm, uint32_t aStack)
    {
        if (const auto* calls = s_calls.load())
            return calls->registration(apViewer, apTarget, apVm, aStack, &Real);
        return Real(apViewer, apTarget, apVm, aStack);
    }
};

Initializer s_install([] {
    Install<Phase>();
    Install<List>();
    Install<Command<21402>>();
    Install<Command<21405>>();
    Install<Command<21406>>();
    Install<Command<21422>>();
    Install<Command<21474>>();
    Install<Command<21475>>();
    Install<Command<21476>>();
    Install<Command<21577>>();
    Install<Command<21649>>();
    Install<Command<21652>>();
    Install<Command<21653>>();
    Install<Command<21654>>();
    Install<Command<21709>>();
    Install<SameLocation>();
    Install<Poll>();
    Install<Check>();
    Install<RegisterSight>();
    LockOrder::IgnoreFrames(EntryOf<List>());
});
} // namespace

void SetSpatialCalls(const SpatialCalls* apCalls)
{
    s_calls.store(apCalls);
}
} // namespace Hooks
