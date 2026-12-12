#pragma once
#include <Functions/Screen.h>

namespace Hooks
{
struct ScreenCalls
{
    bool (*box)(const MessageText*, IMessageBoxCallback*, const MessageButtons*);
    bool (*hud)(const char*);
};

void SetScreenCalls(const ScreenCalls* apCalls);
#if COOP_TEST_HARNESS
void SetHudObserver(void (*apShown)(const char*));
#endif
} // namespace Hooks
