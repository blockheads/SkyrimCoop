#if COOP_TEST_HARNESS
#include <Functions/Core.h>
#include <Functions/Interface.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <Intercepts/TestConsole.h>

namespace Hooks
{
namespace
{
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

struct CompileLine : Detour<441582>
{
    static void Hook(Script* apScript, void* apCompiler, uint32_t aName, void* apTarget)
    {
        if (s_callbacks.compile)
            return s_callbacks.compile(apScript, apCompiler, aName, apTarget, &Real);
        Real(apScript, apCompiler, aName, apTarget);
    }
};

Initializer s_console([] {
    Install<Print>();
    Install<RunQueued>();
    Install<CompileLine>();
});
} // namespace

void SetConsoleCapture(ConsoleCallbacks aCallbacks)
{
    s_callbacks = aCallbacks;
}
} // namespace Hooks
#endif
