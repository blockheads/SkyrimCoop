
#include <HookSwitch.h>
#include <Hooks/UiCallbacks.h>


#include "BSGraphics/BSGraphicsRenderer.h"
#include <Main.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <Hooks/Sides.h>
#include <VersionDb.h>
#include <Functions/Graphics.h>


namespace BSGraphics
{
namespace
{
bool s_rendererAttached = false; // the plugin's renderer has the device (UiCallbacks)
WNDPROC RealWndProc = nullptr;
RendererWindow* g_RenderWindow = nullptr;

static constexpr char kTogetherWindowName[]{"Skyrim Together"};

// WNDPROC seems to be part of the renderer
LRESULT CALLBACK Hook_WndProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
    // Closing the window (its X, Alt+F4) quits as qqq does, the window kept: the game's WindowProc (36649) lets it
    // be destroyed first, and the frame still run after it resizes its swap chain (docs/re/systems/game-window.md).
    if (uMsg == WM_CLOSE)
    {
        if (Main* pMain = Main::Get())
        {
            pMain->quitGame = true;
            return 0;
        }
    }
    return RealWndProc(hwnd, uMsg, wParam, lParam);
}

struct Renderer_Init : Hooks::Detour<77226>
{
    static void Hook(Renderer* self, BSGraphics::RendererInitOSData* aOSData, const BSGraphics::ApplicationWindowProperties* aFBData, BSGraphics::RendererInitReturn* aOut)
    {
        // No icon: the former launcher's is gone.
        aOSData->hIcon = nullptr;
        // Append our window name.
        aOSData->pClassName = kTogetherWindowName;

        RealWndProc = aOSData->pWndProc;
        aOSData->pWndProc = Hook_WndProc;

        Real(self, aOSData, aFBData, aOut);

        // This how the game does it too
        g_RenderWindow = &self->Data.RenderWindowA[0];

        const auto cAttach = UiCallbacks::Get().AttachRenderer;
        s_rendererAttached = cAttach && cAttach(self->Data.RenderWindowA[0].pSwapChain, true);
    }
};

void (*StopTimer)(int) = nullptr;

// IMenu::PostDisplay (33632, vtable slot 6): displays the menu's movie. The UI's draw (0x14116AC80) runs it for each
// menu in depth order, the Cursor Menu last: our UI drawn just before it sits under the cursor.
using TPostDisplay = void(void*);
TPostDisplay* RealCursorPostDisplay = nullptr;

void Hook_CursorPostDisplay(void* apMenu)
{
    if (s_rendererAttached)
        UiCallbacks::Get().CursorDisplay();
    RealCursorPostDisplay(apMenu);
}

// Insert us at the End
void Hook_StopTimer(int type)
{
    // Hot reloaded into a running game: the device was created in an earlier load.
    if (!s_rendererAttached)
    {
        const RendererWindow* pWindow = GetMainWindow();
        const auto cAttach = UiCallbacks::Get().AttachRenderer;
        s_rendererAttached = pWindow && pWindow->pSwapChain && cAttach && cAttach(pWindow->pSwapChain, false);
    }
    if (s_rendererAttached)
        UiCallbacks::Get().Render();

    StopTimer(type);
}

Hooks::Initializer s_viewportHooks(
    []
    {
        const HookGate cGate(__FILE__);
        const VersionDbPtr<void> initWindowLoc(77226);
        // patch dwStyle in BSGraphics::InitWindows
        Hooks::Put(mem::pointer(initWindowLoc.GetPtr()) + 0x174 + 1, WS_OVERLAPPEDWINDOW);

        const VersionDbPtr<void> windowLoc(68781);
        // TODO: move me to input patches.
        // don't let the game steal the media keys in windowed mode
        Hooks::Put(
            mem::pointer(windowLoc.GetPtr()) + 0x55 + 2,
            /*strip DISCL_EXCLUSIVE bits and append DISCL_NONEXCLUSIVE*/ 3);

        const VersionDbPtr<void> timerLoc(77246);

        Hooks::SwapCall(mem::pointer(timerLoc.GetPtr()) + 9, StopTimer, &Hook_StopTimer);

        // CursorMenu's vtable (215246), docs/re/systems/ui-rendering.md.
        const VersionDbPtr<void*> cursorVTable(215246);
        void** pSlot = cursorVTable.Get() + 6;
        RealCursorPostDisplay = reinterpret_cast<TPostDisplay*>(*pSlot);
        Hooks::Put(mem::pointer(pSlot), reinterpret_cast<void*>(&Hook_CursorPostDisplay));

        // Once we find a proper way to locate it for different versions, go back to swapcall
        // Hooks::SwapCall(mem::pointer(initLoc.GetPtr()) + 0xD1A, Renderer_Init, &Hook_Renderer_Init);
        Hooks::InstallImmediate<Renderer_Init>();
    });
} // namespace

Renderer* Renderer::Get() noexcept
{
    POINTER_SKYRIMSE(Renderer, s_renderer, 411393);
    return s_renderer.Get();
}

RendererWindow* GetMainWindow()
{
    // Hot reloaded into a running game: Hook_Renderer_Init ran in an earlier load.
    if (!g_RenderWindow && Renderer::Get()->Data.RenderWindowA[0].hWnd)
        g_RenderWindow = &Renderer::Get()->Data.RenderWindowA[0];

    return g_RenderWindow;
}

bool RendererWindow::IsForeground()
{
    return GetForegroundWindow() == hWnd;
}
} // namespace BSGraphics
