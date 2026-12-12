#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/TestConsole.h>
#include <utility>
#if COOP_TEST_HARNESS
#include <Intercepts/TraceDetours.h>
#endif

namespace Hooks
{
namespace
{
ConsoleLine s_line{};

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
    Install<Trace::Print>();
    Install<Trace::RunQueued>();
#endif
    Install<CompileLine>();
});
} // namespace

ConsoleLine SetConsoleLine(ConsoleLine aLine)
{
    return std::exchange(s_line, aLine);
}
} // namespace Hooks
