#include <Functions/Core.h>
#include <Hooks/Initializer.h>
#include <Hooks/Detour.h>
#include <Intercepts/Screen.h>
#include <atomic>

namespace Hooks
{
namespace
{
std::atomic<const ScreenCalls*> s_calls;
#if COOP_TEST_HARNESS
std::atomic<void (*)(const char*)> s_observe;
#endif

struct ScriptBox : Detour<442726>
{
    static bool Hook(const MessageText* apText, IMessageBoxCallback** appReply, uint8_t aOffset, uint32_t aType,
                     int32_t aDepth, const MessageButtons* apButtons)
    {
        if (const auto* calls = s_calls.load(); calls && calls->box(apText, appReply ? *appReply : nullptr, apButtons))
            return true;
        return Real(apText, appReply, aOffset, aType, aDepth, apButtons);
    }
};

struct HudMessage : Detour<52933>
{
    static void Hook(const char* apText, const char* apSound, bool aQueue)
    {
        if (const auto* calls = s_calls.load(); calls && calls->hud(apText))
            return;
#if COOP_TEST_HARNESS
        if (const auto shown = s_observe.load())
            shown(apText);
#endif
        Real(apText, apSound, aQueue);
    }
};

Initializer s_screen([] {
    Install<ScriptBox>();
    Install<HudMessage>();
});
} // namespace

void SetScreenCalls(const ScreenCalls* apCalls)
{
    s_calls.store(apCalls);
}

#if COOP_TEST_HARNESS
void SetHudObserver(void (*apShown)(const char*))
{
    s_observe.store(apShown);
}
#endif
} // namespace Hooks
