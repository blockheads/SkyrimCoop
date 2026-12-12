#pragma once
#include <Functions/Core.h>
#include <Functions/Interface.h>
#include <Functions/Misc.h>
#include <Hooks/Detour.h>
#include <Intercepts/Observers.h>

// Only included and installed by the two harness gates in Quests and TestConsole.
// No production hook shares these addresses. Each diagnostic wraps one native call.
namespace Hooks::Trace
{
struct FindFragment : Detour<53429>
{
    static bool Hook(void* apMap, uint32_t aQuest, uint32_t aStage, uint32_t aItem, void* apScript, void* apFunction)
    {
        const bool found = Real(apMap, aQuest, aStage, aItem, apScript, apFunction);
        if (const auto* observe = g_questObserver.load(); observe && found)
            observe->fragment(aQuest);
        return found;
    }
};

struct Print : Detour<51110>
{
    static void Hook(ConsoleLog* apLog, const char* apFormat, va_list aArguments)
    {
        Real(apLog, apFormat, aArguments);
        if (const auto* observe = g_consoleObserver.load())
            observe->printed(apLog);
    }
};

struct RunQueued : Detour<442673>
{
    static void Hook()
    {
        if (const auto* observe = g_consoleObserver.load())
            observe->queue(true);
        Real();
        if (const auto* observe = g_consoleObserver.load())
            observe->queue(false);
    }
};
} // namespace Hooks::Trace
