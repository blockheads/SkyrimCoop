#include <BSGraphics/BSGraphicsRenderer.h>
#include <Functions/Core.h>
#include <Functions/Graphics.h>
#include <HookSwitch.h>
#include <Hooks/CallSite.h>
#include <Hooks/Initializer.h>
#include <Hooks/Memory.h>
#include <Hooks/Sides.h>
#include <Intercepts/Ui.h>
#include <VersionDb.h>
#include <spdlog/spdlog.h>

namespace
{
Hooks::UiCallbacks s_callbacks{};

// Detour the game's procedure so the registered window class survives a plugin swap.
struct WindowProc : Hooks::Detour<36649>
{
    static constexpr bool kRecorded = false;
    static LRESULT Hook(HWND aWindow, UINT aMessage, WPARAM aWord, LPARAM aLong)
    {
        if (aMessage == WM_CLOSE && BSGraphics::RequestClose(aWindow))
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
        if (s_callbacks.created)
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
        const auto* pWindow = BSGraphics::GetMainWindow();
        if (pWindow && pWindow->IsForeground())
            Real(apManager, aDelta);
    }
};

struct SendInputChain : Hooks::Detour<68655>
{
    static void Hook(void* apSource, InputEvent* const* appChain)
    {
        // The UI borrows the entire chain, including text and controller events.
        if (appChain && s_callbacks.takeInput && s_callbacks.takeInput(*appChain))
            return;
        Real(apSource, appChain);
    }
};

Hooks::Initializer s_ui([] {
    const HookGate gate(__FILE__);
    // Window style in Renderer::Init and DirectInput cooperative flags in the keyboard initializer.
    const VersionDbPtr<void> initWindow(77226);
    if (auto* pInit = initWindow.GetPtr())
        Hooks::Put(mem::pointer(pInit) + 0x175, WS_OVERLAPPEDWINDOW);
    const VersionDbPtr<void> keyboard(68781);
    if (auto* pKeyboard = keyboard.GetPtr())
        Hooks::Put(mem::pointer(pKeyboard) + 0x57, 3);

    // CursorMenu inherits IMenu::PostDisplay (33632), the last movie drawn. Renderer::End
    // still reaches StopTimer on frames without a cursor (docs/re/systems/ui-rendering.md).
    const VersionDbPtr<PostDisplay> cursor(215246);
    if (auto* pTable = cursor.Get(); pTable && pTable[6])
    {
        s_postDisplay = pTable[6];
        Hooks::Put(mem::pointer(pTable + 6), &CursorPostDisplay);
    }
    const VersionDbPtr<uint8_t> end(77246);
    if (auto* pEnd = end.Get(); pEnd && Hooks::CallTarget(pEnd + 9))
        Hooks::SwapCall(pEnd + 9, s_stopTimer, &StopTimer);
    else
        spdlog::error("UI: Renderer::End has no StopTimer call at 77246 + 9");

    Hooks::Install<WindowProc>();
    Hooks::Install<InitRenderer>();
    Hooks::Install<PollDevices>();
    Hooks::Install<SendInputChain>();
});
} // namespace

void Hooks::SetUiCallbacks(UiCallbacks aCallbacks) noexcept
{
    s_callbacks = aCallbacks;
}
