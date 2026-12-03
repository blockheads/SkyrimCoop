#include <ConsoleHook.h>

#include <Forms/Script.h>
#include <Forms/TESForm.h>
#include <TESObjectREFR.h>
#include <HookSwitch.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Interface/ConsoleLines.h>
#include <RTTI.h>

#include <cctype>
#include <deque>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>

namespace ConsoleHook
{
namespace
{
struct QueuedCommand
{
    std::string Line;
    uint32_t TargetFormId{0};
};

std::mutex s_queueLock;
std::deque<QueuedCommand> s_hostQueue;
std::unordered_map<Script*, uint32_t> s_hostCompiled;

thread_local Script* t_consoleScript = nullptr;
thread_local bool t_inConsoleInvoke = false;
thread_local bool t_suppressRouting = false;
thread_local std::string t_consoleText;

std::string_view TrimAscii(std::string_view aText) noexcept
{
    auto isSpace = [](char ch) { return std::isspace(static_cast<unsigned char>(ch)) != 0; };
    while (!aText.empty() && isSpace(aText.front()))
        aText.remove_prefix(1);
    while (!aText.empty() && isSpace(aText.back()))
        aText.remove_suffix(1);
    return aText;
}

template <class T> struct ScopedValue
{
    T& Ref;
    T Saved;
    ScopedValue(T& aRef, T aNext) noexcept : Ref(aRef), Saved(std::exchange(aRef, std::move(aNext))) {}
    ~ScopedValue() noexcept { Ref = std::move(Saved); }
};

using TCompile = bool(void*, Script*, int32_t, int32_t);
TCompile* RealCompile = nullptr;

// ScriptCompiler::Compile (21954): safe hook alongside harness CompileAndRun_Impl (441582); compilerName 1 is console.
bool HookCompile(void* apCompiler, Script* apScript, int32_t aType, int32_t aCompilerName)
{
    if (aCompilerName != 1 || !apScript)
        return RealCompile(apCompiler, apScript, aType, aCompilerName);

    std::optional<uint32_t> hostTarget;
    {
        std::scoped_lock lock(s_queueLock);
        const std::string_view cText = apScript->text ? TrimAscii(apScript->text) : std::string_view{};
        for (auto it = s_hostQueue.begin(); it != s_hostQueue.end(); ++it)
        {
            if (TrimAscii(it->Line) == cText)
            {
                hostTarget = it->TargetFormId;
                s_hostQueue.erase(it);
                break;
            }
        }
    }

    const bool cOk = RealCompile(apCompiler, apScript, aType, aCompilerName);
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
        if (const auto it = s_hostCompiled.find(apScript); it != s_hostCompiled.end())
        {
            hostTarget = it->second;
            s_hostCompiled.erase(it);
        }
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
    HOOK_ID(21954, &RealCompile, HookCompile);
    HOOK_ID(21886, &RealInvoke, HookInvoke);
});
} // namespace

void QueueHostCommand(std::string aLine, uint32_t aTargetFormId) noexcept
{
    {
        std::scoped_lock lock(s_queueLock);
        s_hostQueue.push_back({aLine, aTargetFormId});
    }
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
