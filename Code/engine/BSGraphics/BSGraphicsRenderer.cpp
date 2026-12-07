
#include <HookSwitch.h>
#include "RenderSystemD3D11.h"

#include "core/World.h"

#include "BSGraphics/BSGraphicsRenderer.h"
#include "BSRandom/BSRandom.h"
#include <Main.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/Initializer.h>
#include <VersionDb.h>

// shared resource by launcher
extern HICON g_SharedWindowIcon;

namespace BSGraphics
{
namespace
{

static RenderSystemD3D11* g_sRs = nullptr;
static WNDPROC RealWndProc = nullptr;
static RendererWindow* g_RenderWindow = nullptr;

static constexpr char kTogetherWindowName[]{"Skyrim Together"};

} // namespace
Renderer* Renderer::Get() noexcept
{
    POINTER_SKYRIMSE(Renderer, s_renderer, 411393);
    return s_renderer.Get();
}

RendererWindow* GetMainWindow()
{
    // Hot reloaded into a running game: Hook_Renderer_Init ran in an earlier load.
    if (!g_RenderWindow)
    {
        if (Renderer::Get()->Data.RenderWindowA[0].hWnd)
            g_RenderWindow = &Renderer::Get()->Data.RenderWindowA[0];
    }
    return g_RenderWindow;
}

bool RendererWindow::IsForeground()
{
    return GetForegroundWindow() == hWnd;
}

Hooks::Trampoline<void(Renderer*, BSGraphics::RendererInitOSData*, const BSGraphics::ApplicationWindowProperties*, BSGraphics::RendererInitReturn*)> Renderer_Init;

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

void Hook_Renderer_Init(Renderer* self, BSGraphics::RendererInitOSData* aOSData, const BSGraphics::ApplicationWindowProperties* aFBData, BSGraphics::RendererInitReturn* aOut)
{
    // we feed this a shared icon as the resource directory of our former launcher data is already overwritten with the
    // game.
    aOSData->hIcon = g_SharedWindowIcon;
    // Append our window name.
    aOSData->pClassName = kTogetherWindowName;

    RealWndProc = aOSData->pWndProc;
    aOSData->pWndProc = Hook_WndProc;

    Renderer_Init(self, aOSData, aFBData, aOut);

    g_sRs = &World::Get().ctx().at<RenderSystemD3D11>();
    // This how the game does it too
    g_RenderWindow = &self->Data.RenderWindowA[0];

    g_sRs->OnDeviceCreation(self->Data.RenderWindowA[0].pSwapChain);
}

void (*StopTimer)(int) = nullptr;

// IMenu::PostDisplay (33632, vtable slot 6): displays the menu's movie. The UI's draw (0x14116AC80) runs it for each
// menu in depth order, the Cursor Menu last: our UI drawn just before it sits under the cursor.
using TPostDisplay = void(void*);
TPostDisplay* RealCursorPostDisplay = nullptr;
void Hook_CursorPostDisplay(void* apMenu)
{
    if (g_sRs)
        g_sRs->OnCursorDisplay();
    RealCursorPostDisplay(apMenu);
}

// Insert us at the End
void Hook_StopTimer(int type)
{
    // Hot reloaded into a running game: the device was created in an earlier load.
    if (!g_sRs)
    {
        RendererWindow* pWindow = GetMainWindow();
        g_sRs = pWindow && pWindow->pSwapChain ? World::Get().ctx().find<RenderSystemD3D11>() : nullptr;
        if (g_sRs)
            g_sRs->OnDeviceCreation(pWindow->pSwapChain, false);
    }
    if (g_sRs)
        g_sRs->OnRender();

    StopTimer(type);
}

static Hooks::Initializer s_viewportHooks(
    []()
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
        HOOK_ID_IMMEDIATE(77226, Renderer_Init, &Hook_Renderer_Init);
    });
} // namespace BSGraphics
