#include <ConsoleHook.h>

#include <Forms/Script.h>
#include <Forms/TESForm.h>
#include <TESObjectREFR.h>
#include <Interface/ConsoleLines.h>

#include <cctype>
#include <utility>
#include <HookSwitch.h>
#include <Hooks/Sides.h>
#include <Functions/Core.h>
#include <Functions/Forms.h>
#include <ScopedSet.h>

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
    const auto isSpace = [](char ch) { return std::isspace(static_cast<unsigned char>(ch)) != 0; };
    while (!aText.empty() && isSpace(aText.front()))
        aText.remove_prefix(1);
    while (!aText.empty() && isSpace(aText.back()))
        aText.remove_suffix(1);
    return aText;
}

// ScriptCompiler::Compile (21954): safe 5-arg hook alongside harness CompileAndRun_Impl (441582); name 1 is console.
struct Compile : Hooks::Detour<21954>
{
    static bool Hook(void* apCompiler, Script* apScript, TESObjectREFR* apTarget, int32_t aCompilerName, bool aUnk5)
    {
        if (aCompilerName != 1 || !apScript)
            return Real(apCompiler, apScript, apTarget, aCompilerName, aUnk5);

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

        const bool cOk = Real(apCompiler, apScript, apTarget, aCompilerName, aUnk5);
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
};

// Script::Invoke (21886): receives apTarget and runs compiled console script bytecode.
struct Invoke : Hooks::Detour<21886>
{
    static bool Hook(Script* apScript, TESObjectREFR* apTarget, void* apUnk3, void* apUnk4, bool aUnk5)
    {
        if (!apScript)
            return Real(apScript, apTarget, apUnk3, apUnk4, aUnk5);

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
            const ScopedSet suppress(t_suppressRouting, true);
            return Real(apScript, pResolved, apUnk3, apUnk4, aUnk5);
        }

        if (apScript == t_consoleScript)
        {
            t_consoleScript = nullptr;
            const ScopedSet active(t_inConsoleInvoke, true);
            const ScopedSet text(t_consoleText, apScript->text ? std::string(apScript->text) : std::string{});
            return Real(apScript, apTarget, apUnk3, apUnk4, aUnk5);
        }

        return Real(apScript, apTarget, apUnk3, apUnk4, aUnk5);
    }
};

Hooks::Initializer s_hooks([] {
    const HookGate cGate(__FILE__);
    Hooks::Install<Compile>();
    Hooks::Install<Invoke>();
});
} // namespace

void QueueHostCommand(const std::string& aLine, uint32_t aTargetFormId) noexcept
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
