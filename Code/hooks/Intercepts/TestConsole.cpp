#include <Functions/Core.h>
#include <Functions/Interface.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/TestConsole.h>
#include <utility>
#if COOP_TEST_HARNESS
#include <Intercepts/Observers.h>
#endif

namespace Hooks
{
namespace
{
ConsoleLine s_line{};

struct Print : Detour<51110>
{
    static void Hook(ConsoleLog* apLog, const char* apFormat, va_list aArguments)
    {
        Real(apLog, apFormat, aArguments);
#if COOP_TEST_HARNESS
        if (const auto* observe = g_consoleObserver.load())
            observe->printed(apLog);
#endif
    }
};

struct RunQueued : Detour<442673>
{
    static void Hook()
    {
#if COOP_TEST_HARNESS
        if (const auto* observe = g_consoleObserver.load())
            observe->queue(true);
#endif
        Real();
#if COOP_TEST_HARNESS
        if (const auto* observe = g_consoleObserver.load())
            observe->queue(false);
#endif
    }
};

struct CompileLine : Detour<441582>
{
    static void Hook(Script* apScript, void* apCompiler, uint32_t aName, void* apTarget)
    {
        if (s_line)
            return s_line(apScript, apCompiler, aName, apTarget, &Real);
        Real(apScript, apCompiler, aName, apTarget);
    }
};

Initializer s_console([] {
#if COOP_TEST_HARNESS
    Install<Print>();
    Install<RunQueued>();
#endif
    Install<CompileLine>();
});
} // namespace

ConsoleLine SetConsoleLine(ConsoleLine aLine)
{
    return std::exchange(s_line, aLine);
}
} // namespace Hooks
