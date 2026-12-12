#pragma once
#include <Functions/Forms.h>

struct ConsoleLog;

namespace Hooks
{
using ConsoleLine = void (*)(Script*, void*, uint32_t, void*, Engine::SignatureOf<441582>*);
void SetConsoleLine(ConsoleLine aLine);

#if COOP_TEST_HARNESS
struct ConsoleCallbacks
{
    void (*printed)(ConsoleLog*);
    void (*queue)(void (*)());
    ConsoleLine compile;
};
void SetConsoleCapture(ConsoleCallbacks aCallbacks);
#endif
} // namespace Hooks
