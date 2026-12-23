#include <BSCore/LockOrder.h>
#include <Functions/References.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Scripts.h>
#include <atomic>

namespace Hooks
{
namespace
{
std::atomic<const ScriptCalls*> s_calls;

struct SendEvent : Detour<104800>
{
    static constexpr bool kRecorded = false;
    static void Hook(void* apVm, uint64_t aHandle, const BSFixedString& aEvent, void* apArgs)
    {
        if (const auto* calls = s_calls.load())
            return calls->event(apVm, aHandle, aEvent, apArgs, _ReturnAddress(), &Real);
        Real(apVm, aHandle, aEvent, apArgs);
    }
};

struct CallQuery : Detour<104943>
{
    static constexpr bool kRecorded = false;
    static void* Hook(void* apQuery, int32_t aType, void* apObject, const BSFixedString* apName,
                      const BSScript::Variable* apSelf, const BSScript::Arguments* apArgs)
    {
        auto* result = Real(apQuery, aType, apObject, apName, apSelf, apArgs);
        if (const auto* calls = s_calls.load())
            calls->query(apQuery, apSelf, apArgs, apName);
        return result;
    }
};

struct DestroyQuery : Detour<105032>
{
    static constexpr bool kRecorded = false;
    static void* Hook(void* apQuery, uint32_t aFlags)
    {
        if (const auto* calls = s_calls.load())
            calls->discard(apQuery);
        return Real(apQuery, aFlags);
    }
};

struct StartStack : Detour<104848>
{
    static constexpr bool kRecorded = false;
    static bool Hook(void* apVm, BSScript::Stack* apStack, void** appQuery)
    {
        if (const auto* calls = s_calls.load())
            calls->start(appQuery ? *appQuery : nullptr, apStack);
        return Real(apVm, apStack, appQuery);
    }
};

struct EndStack : Detour<104480>
{
    static constexpr bool kRecorded = false;
    static void* Hook(BSScript::Stack* apStack)
    {
        if (const auto* calls = s_calls.load())
            calls->end(apStack);
        return Real(apStack);
    }
};

struct CallNative : Detour<104651>
{
    static constexpr bool kRecorded = false;
    static BSScript::CallResult Hook(BSScript::IFunction* apFunction, BSScript::Stack** appStack, void* apLogger,
                                     BSScript::IVirtualMachine* apVm, bool aFlag)
    {
        if (const auto* calls = s_calls.load())
            return calls->native(apFunction, appStack, apLogger, apVm, aFlag, &Real);
        return Real(apFunction, appStack, apLogger, apVm, aFlag);
    }
};

struct CallMethod : Detour<105466>
{
    static constexpr bool kRecorded = false;
    static BSScript::CallResult Hook(BSScript::IFunction* apFunction, BSScript::Stack** appStack, void* apLogger,
                                     BSScript::IVirtualMachine* apVm, bool aFlag)
    {
        if (const auto* calls = s_calls.load())
            return calls->method(apFunction, appStack, apLogger, apVm, aFlag, &Real);
        return Real(apFunction, appStack, apLogger, apVm, aFlag);
    }
};

struct Compare : Detour<105220>
{
    static constexpr bool kRecorded = false;
    static int64_t Hook(BSScript::CodeTasklet* apTask, BSScript::Variable* apLeft, BSScript::Variable* apRight)
    {
        if (const auto* calls = s_calls.load(); calls && calls->equal(apTask, apLeft, apRight))
            return 0;
        return Real(apTask, apLeft, apRight);
    }
};

struct QueueJob : Detour<53954>
{
    static constexpr bool kRecorded = false;
    static bool Hook(void* apVm, GuestScripts::DelayFunctor** appJob)
    {
        return PostScriptJob(apVm, appJob, &Real);
    }
};

struct MoveJob : Detour<56101>
{
    static BSScript::Variable* Hook(GuestScripts::DelayFunctor* apJob, BSScript::Variable* apResult)
    {
        if (const auto* calls = s_calls.load())
            if (const auto result = calls->move(apJob, apResult, &Changed))
                return *result;
        return Real(apJob, apResult);
    }

  private:
    static BSScript::Variable* Changed(GuestScripts::DelayFunctor* apJob, BSScript::Variable* apResult)
    {
        const LockOrder::ChangedCall mark;
        return Real(apJob, apResult);
    }
};

struct CastJob : Detour<55744>
{
    static BSScript::Variable* Hook(GuestScripts::DelayFunctor* apJob, BSScript::Variable* apResult)
    {
        if (const auto* calls = s_calls.load())
            return calls->cast(apJob, apResult, &Real);
        return Real(apJob, apResult);
    }
};

struct AddJob : Detour<56095>
{
    static BSScript::Variable* Hook(AddItemFunctor* apJob, BSScript::Variable* apResult)
    {
        if (const auto* calls = s_calls.load())
            return calls->add(apJob, apResult, &Real);
        return Real(apJob, apResult);
    }
};

struct RemoveJob : Detour<56098>
{
    static BSScript::Variable* Hook(RemoveItemFunctor* apJob, BSScript::Variable* apResult)
    {
        if (const auto* calls = s_calls.load())
            return calls->remove(apJob, apResult, &Real);
        return Real(apJob, apResult);
    }
};

struct CheckItem : Detour<29924>
{
    static constexpr bool kRecorded = false;
    static bool Hook(const TESConditionItem* apItem, ConditionCheckParams& aParams)
    {
        if (const auto* calls = s_calls.load())
            if (const auto result = calls->condition(apItem, aParams, &Changed))
                return *result;
        return Real(apItem, aParams);
    }

  private:
    static bool Changed(const TESConditionItem* apItem, ConditionCheckParams& aParams)
    {
        const LockOrder::ChangedCall mark;
        return Real(apItem, aParams);
    }
};

Initializer s_install([] {
    Install<SendEvent>();
    Install<CallQuery>();
    Install<DestroyQuery>();
    Install<StartStack>();
    Install<EndStack>();
    Install<CallNative>();
    Install<CallMethod>();
    Install<Compare>();
    Install<QueueJob>();
    Install<MoveJob>();
    Install<CastJob>();
    Install<AddJob>();
    Install<RemoveJob>();
    Install<CheckItem>();
    // The engine dispatches trigger events under its world lock and runs conditions across subsystems.
});
} // namespace

bool PostScriptJob(void* apVm, GuestScripts::DelayFunctor** appJob, Engine::SignatureOf<53955>* apReal)
{
    if (const auto* calls = s_calls.load())
        return calls->queue(apVm, appJob, apReal);
    return apReal(apVm, appJob);
}

void SetScriptCalls(const ScriptCalls* apCalls)
{
    s_calls.store(apCalls);
}
} // namespace Hooks
