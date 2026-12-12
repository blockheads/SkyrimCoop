#include <BSCore/LockOrder.h>
#include <BSGraphics/BSGraphicsRenderer.h>
#include <Functions/Core.h>
#include <Functions/Graphics.h>
#include <HookSwitch.h>
#include <DirectCall.h>
#include <Hooks/Initializer.h>
#include <Hooks/Memory.h>
#include <Hooks/Detour.h>
#include <Intercepts/Ui.h>
#include <RuntimeVersion.h>
#include <VersionDb.h>
#include <spdlog/spdlog.h>
#if COOP_TEST_HARNESS
#include <atomic>
#endif

namespace
{
Hooks::UiCallbacks s_callbacks{};
#if COOP_TEST_HARNESS
std::atomic<const Hooks::InputProbe*> s_probe;
#endif

// Detour the game's procedure so the registered window class survives a plugin swap.
struct WindowProc : Hooks::Detour<36649>
{
    static constexpr bool kRecorded = false;
    static LRESULT Hook(HWND aWindow, UINT aMessage, WPARAM aWord, LPARAM aLong)
    {
        if (aMessage == WM_CLOSE && s_callbacks.requestClose && s_callbacks.requestClose(aWindow))
            return 0;
        return Real(aWindow, aMessage, aWord, aLong);
    }
};

struct InitRenderer : Hooks::Detour<77226>
{
    static void Hook(BSGraphics::Renderer* apRenderer, BSGraphics::RendererInitOSData* apOS,
                     const BSGraphics::ApplicationWindowProperties* apProperties, BSGraphics::RendererInitReturn* apOut)
    {
        if (apOS && s_callbacks.prepare)
            s_callbacks.prepare(*apOS);
        Real(apRenderer, apOS, apProperties, apOut);
        if (apRenderer && s_callbacks.created)
            s_callbacks.created(*apRenderer);
    }
};

using PostDisplay = void (*)(void*);
PostDisplay s_postDisplay;
void CursorPostDisplay(void* apMenu)
{
    if (s_callbacks.cursorDisplay)
        s_callbacks.cursorDisplay();
    s_postDisplay(apMenu);
}

void (*s_stopTimer)(int);
void StopTimer(int aType)
{
    if (s_callbacks.render)
        s_callbacks.render();
    s_stopTimer(aType);
}

struct PollDevices : Hooks::Detour<68617>
{
    static void Hook(BSInputDeviceManager* apManager, float aDelta)
    {
#if COOP_TEST_HARNESS
        if (const auto* probe = s_probe.load(); probe && !probe->pollDevices)
            return;
#endif
        if (!s_callbacks.pollDevices || s_callbacks.pollDevices())
            Real(apManager, aDelta);
    }
};

struct SendInputChain : Hooks::Detour<68655>
{
    static void Hook(void* apSource, InputEvent* const* appChain)
    {
        // The UI borrows the entire chain, including text and controller events.
        const bool taken = appChain && s_callbacks.takeInput && s_callbacks.takeInput(*appChain);
#if COOP_TEST_HARNESS
        if (const auto* probe = s_probe.load(); probe && appChain)
            probe->sent(*appChain, taken);
#endif
        if (!taken)
            Real(apSource, appChain);
    }
};

void ConfigureWindow()
{
    // Window style in Renderer::Init and DirectInput cooperative flags in the keyboard initializer.
    const VersionDbPtr<void> initWindow(77226);
    if (auto* pInit = initWindow.GetPtr())
        Hooks::Put(mem::pointer(pInit) + SkyrimRuntime::RendererWindowStyle, WS_OVERLAPPEDWINDOW);
    const VersionDbPtr<void> keyboard(68781);
    if (auto* pKeyboard = keyboard.GetPtr())
        Hooks::Put(mem::pointer(pKeyboard) + SkyrimRuntime::KeyboardCooperativeFlags, 3);
}

void InstallRenderCallbacks()
{
    // CursorMenu inherits IMenu::PostDisplay (33632), the last movie drawn. Renderer::End
    // still reaches StopTimer on frames without a cursor (docs/re/systems/ui-rendering.md).
    const VersionDbPtr<PostDisplay> cursor(215246);
    if (auto* pTable = cursor.Get(); pTable && pTable[SkyrimRuntime::CursorPostDisplaySlot])
    {
        s_postDisplay = pTable[SkyrimRuntime::CursorPostDisplaySlot];
        Hooks::Put(mem::pointer(pTable + SkyrimRuntime::CursorPostDisplaySlot), &CursorPostDisplay);
    }
    const VersionDbPtr<uint8_t> end(77246);
    if (auto* pEnd = end.Get(); pEnd && DirectCall::Target(pEnd + SkyrimRuntime::RendererStopTimerCall))
        Hooks::SwapCall(pEnd + SkyrimRuntime::RendererStopTimerCall, s_stopTimer, &StopTimer);
    else
        spdlog::error("UI: Renderer::End has no StopTimer call at 77246 + {:#x}",
                      SkyrimRuntime::RendererStopTimerCall);
}

Hooks::Initializer s_ui([] {
    const HookGate gate(__FILE__);
    ConfigureWindow();
    InstallRenderCallbacks();
    Hooks::Install<WindowProc>();
    Hooks::Install<InitRenderer>();
    Hooks::Install<PollDevices>();
    Hooks::Install<SendInputChain>();
    // Vanilla input sinks run below both pass-through frames after our callbacks return.
    LockOrder::IgnoreFrames(Hooks::EntryOf<PollDevices>());
    LockOrder::IgnoreFrames(Hooks::EntryOf<SendInputChain>());
});
} // namespace

#if COOP_TEST_HARNESS
void Hooks::SetInputProbe(const InputProbe* apProbe) noexcept
{
    s_probe.store(apProbe);
}
#endif

void Hooks::SetUiCallbacks(UiCallbacks aCallbacks) noexcept
{
    s_callbacks = aCallbacks;
}
