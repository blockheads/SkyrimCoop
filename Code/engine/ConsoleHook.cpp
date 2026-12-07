#include <ConsoleHook.h>

#include <Forms/Script.h>
#include <Forms/TESForm.h>
#include <TESObjectREFR.h>
#include <HookSwitch.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Interface/ConsoleLines.h>
#include <RTTI.h>

#include <utility>

namespace ConsoleHook
{
namespace
{
thread_local Script* t_consoleScript = nullptr;
thread_local bool t_inConsoleInvoke = false;
thread_local bool t_hostRun = false;
thread_local std::string t_consoleText;

template <class T> struct ScopedValue
{
    T& Ref;
    T Saved;
    ScopedValue(T& aRef, T aNext) noexcept : Ref(aRef), Saved(std::exchange(aRef, std::move(aNext))) {}
    ~ScopedValue() noexcept { Ref = std::move(Saved); }
};

using TCompile = bool(void*, Script*, TESObjectREFR*, int32_t, bool);
TCompile* RealCompile = nullptr;

// ScriptCompiler::Compile (21954): safe 5-arg hook alongside harness CompileAndRun_Impl (441582); name 1 is console.
bool HookCompile(void* apCompiler, Script* apScript, TESObjectREFR* apTarget, int32_t aCompilerName, bool aUnk5)
{
    const bool cOk = RealCompile(apCompiler, apScript, apTarget, aCompilerName, aUnk5);
    if (cOk && aCompilerName == 1 && apScript && !t_hostRun)
        t_consoleScript = apScript;
    return cOk;
}

using TInvoke = bool(Script*, TESObjectREFR*, void*, void*, bool);
TInvoke* RealInvoke = nullptr;

// Script::Invoke (21886): runs a compiled console line; this game's own typed line may route to the host.
bool HookInvoke(Script* apScript, TESObjectREFR* apTarget, void* apUnk3, void* apUnk4, bool aUnk5)
{
    if (apScript && apScript == t_consoleScript)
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
    HOOK_ID(21954, &RealCompile, HookCompile);
    HOOK_ID(21886, &RealInvoke, HookInvoke);
});
} // namespace

void RunHostCommand(const std::string& acLine, uint32_t aTargetFormId) noexcept
{
    auto* pTarget = aTargetFormId ? Cast<TESObjectREFR>(TESForm::GetById(aTargetFormId)) : nullptr;
    if (aTargetFormId && !pTarget)
        return;
    spdlog::info("Console: a guest's line '{}' runs on {:X}", acLine, aTargetFormId);
    ScopedValue hostRun(t_hostRun, true);
    ConsoleLines::Run(acLine.c_str(), pTarget);
}

bool InGuestConsole() noexcept
{
    return t_inConsoleInvoke;
}

std::string_view CurrentLine() noexcept
{
    return t_consoleText;
}
} // namespace ConsoleHook
