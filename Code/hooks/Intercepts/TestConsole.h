#pragma once
#include <Functions/Forms.h>

struct ConsoleLog;

namespace Hooks
{
struct ConsoleCallbacks
{
    void (*printed)(ConsoleLog*);
    void (*queue)(void (*)());
    void (*compile)(Script*, void*, uint32_t, void*, Engine::SignatureOf<441582>*);
};
void SetConsoleCapture(ConsoleCallbacks aCallbacks);
} // namespace Hooks
