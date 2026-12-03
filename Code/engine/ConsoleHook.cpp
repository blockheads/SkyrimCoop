#include <ConsoleHook.h>

#include <Forms/Script.h>
#include <Forms/TESForm.h>
#include <TESObjectREFR.h>
#include <HookSwitch.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Interface/ConsoleLines.h>
#include <RTTI.h>

#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>

namespace ConsoleHook
{
namespace
{
std::mutex s_queueLock;
// Keyed by the exact heap Script::text allocation produced inside QueueHostCommand (Script::SetCommand 21883).
std::unordered_map<const void*, uint32_t> s_hostTargets;
std::unordered_map<Script*, uint32_t> s_hostCompiled;

thread_local std::optional<uint32_t> t_queueingHostTarget;
thread_local Script* t_consoleScript = nullptr;
thread_local bool t_inConsoleInvoke = false;
thread_local bool t_suppressRouting = false;
thread_local std::string t_consoleText;

template <class T> struct ScopedValue
{
    T& Ref;
    T Saved;
    ScopedValue(T& aRef, T aNext) noexcept : Ref(aRef), Saved(std::exchange(aRef, std::move(aNext))) {}
    ~ScopedValue() noexcept { Ref = std::move(Saved); }
};

using TSetCommand = void(Script*, const char*);
TSetCommand* RealSetCommand = nullptr;

// Script::SetCommand (21883): binds the host target to the exact queue slot allocation created inside QueueHostCommand.
void HookSetCommand(Script* apScript, const char* acpText)
{
    if (apScript && apScript->text)
    {
        std::scoped_lock lock(s_queueLock);
        s_hostTargets.erase(apScript->text);
        s_hostCompiled.erase(apScript);
    }
    RealSetCommand(apScript, acpText);
    if (apScript && apScript->text && t_queueingHostTarget)
    {
        std::scoped_lock lock(s_queueLock);
        s_hostTargets[apScript->text] = *t_queueingHostTarget;
    }
}

using TCompile = bool(void*, Script*, TESObjectREFR*, int32_t, bool);
TCompile* RealCompile = nullptr;

// ScriptCompiler::Compile (21954): safe 5-arg hook alongside harness CompileAndRun_Impl (441582); name 1 is console.
bool HookCompile(void* apCompiler, Script* apScript, TESObjectREFR* apTarget, int32_t aCompilerName, bool aUnk5)
{
    if (aCompilerName != 1 || !apScript)
        return RealCompile(apCompiler, apScript, apTarget, aCompilerName, aUnk5);

    std::optional<uint32_t> hostTarget;
    if (apScript->text)
    {
        std::scoped_lock lock(s_queueLock);
        if (const auto node = s_hostTargets.extract(apScript->text))
            hostTarget = node.mapped();
    }

    const bool cOk = RealCompile(apCompiler, apScript, apTarget, aCompilerName, aUnk5);
    if (!cOk)
        return false;

    if (hostTarget)
    {
        std::scoped_lock lock(s_queueLock);
        s_hostCompiled[apScript] = *hostTarget;
    }
    else
    {
        t_consoleScript = apScript;
    }
    return true;
}

using TInvoke = bool(Script*, TESObjectREFR*, void*, void*, bool);
TInvoke* RealInvoke = nullptr;

// Script::Invoke (21886): receives apTarget and runs compiled console script bytecode.
bool HookInvoke(Script* apScript, TESObjectREFR* apTarget, void* apUnk3, void* apUnk4, bool aUnk5)
{
    if (!apScript)
        return RealInvoke(apScript, apTarget, apUnk3, apUnk4, aUnk5);

    std::optional<uint32_t> hostTarget;
    {
        std::scoped_lock lock(s_queueLock);
        if (const auto node = s_hostCompiled.extract(apScript))
            hostTarget = node.mapped();
    }

    if (hostTarget)
    {
        TESObjectREFR* pResolved = apTarget;
        if (*hostTarget != 0)
        {
            pResolved = Cast<TESObjectREFR>(TESForm::GetById(*hostTarget));
            if (!pResolved)
                return false;
        }
        ScopedValue suppress(t_suppressRouting, true);
        return RealInvoke(apScript, pResolved, apUnk3, apUnk4, aUnk5);
    }

    if (apScript == t_consoleScript)
    {
        t_consoleScript = nullptr;
        ScopedValue active(t_inConsoleInvoke, true);
        ScopedValue text(t_consoleText, apScript->text ? std::string(apScript->text) : std::string{});
        return RealInvoke(apScript, apTarget, apUnk3, apUnk4, aUnk5);
    }

    return RealInvoke(apScript, apTarget, apUnk3, apUnk4, aUnk5);
}

Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    HOOK_ID(21883, &RealSetCommand, HookSetCommand);
    HOOK_ID(21954, &RealCompile, HookCompile);
    HOOK_ID(21886, &RealInvoke, HookInvoke);
});
} // namespace

void QueueHostCommand(std::string aLine, uint32_t aTargetFormId) noexcept
{
    ScopedValue queueing(t_queueingHostTarget, std::optional<uint32_t>(aTargetFormId));
    ConsoleLines::Execute(aLine.c_str());
}

bool InGuestConsole() noexcept
{
    return t_inConsoleInvoke && !t_suppressRouting;
}

std::string_view CurrentLine() noexcept
{
    return t_consoleText;
}
} // namespace ConsoleHook
