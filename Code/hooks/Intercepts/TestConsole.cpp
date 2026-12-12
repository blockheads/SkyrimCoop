#include <Functions/Core.h>
#include <Functions/Interface.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/TestConsole.h>

namespace Hooks
{
namespace
{
ConsoleLine s_line{};

#if COOP_TEST_HARNESS
ConsoleCallbacks s_callbacks{};

struct Print : Detour<51110>
{
    static void Hook(ConsoleLog* apLog, const char* apFormat, va_list aArguments)
    {
        Real(apLog, apFormat, aArguments);
        if (s_callbacks.printed)
            s_callbacks.printed(apLog);
    }
};

struct RunQueued : Detour<442673>
{
    static void Hook()
    {
        if (s_callbacks.queue)
            return s_callbacks.queue(&Real);
        Real();
    }
};

#endif

// One detour in either build. The harness may supply a selected reference before the native call.
struct CompileLine : Detour<441582>
{
    static void Hook(Script* apScript, void* apCompiler, uint32_t aName, void* apTarget)
    {
#if COOP_TEST_HARNESS
        if (s_callbacks.compile)
            return s_callbacks.compile(apScript, apCompiler, aName, apTarget, &Run);
#endif
        Run(apScript, apCompiler, aName, apTarget);
    }

    static void Run(Script* apScript, void* apCompiler, uint32_t aName, void* apTarget)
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

void SetConsoleLine(ConsoleLine aLine)
{
    s_line = aLine;
}

#if COOP_TEST_HARNESS
void SetConsoleCapture(ConsoleCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}
#endif
} // namespace Hooks
