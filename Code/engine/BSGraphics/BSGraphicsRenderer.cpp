#include "BSGraphics/BSGraphicsRenderer.h"
#include <Main.h>
#include <VersionDb.h>

namespace BSGraphics
{
Renderer* Renderer::Get() noexcept
{
    POINTER_SKYRIMSE(Renderer, s_renderer, 411393);
    return s_renderer.Get();
}

RendererWindow* GetMainWindow() noexcept
{
    auto* pRenderer = Renderer::Get();
    if (!pRenderer)
        return nullptr;
    auto& window = pRenderer->Data.RenderWindowA[0];
    return window.hWnd ? &window : nullptr;
}

bool RendererWindow::IsForeground() const noexcept
{
    return GetForegroundWindow() == hWnd;
}

bool RequestClose(HWND aWindow) noexcept
{
    // WinMain (36544) can run one more frame before checking quitGame. Keep its swap chain alive.
    const auto* pWindow = GetMainWindow();
    auto* pMain = Main::Get();
    if (!pWindow || pWindow->hWnd != aWindow || !pMain)
        return false;
    pMain->quitGame = true;
    return true;
}
} // namespace BSGraphics
