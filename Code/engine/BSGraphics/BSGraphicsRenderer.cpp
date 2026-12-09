


#include "BSGraphics/BSGraphicsRenderer.h"
#include <Main.h>
#include <VersionDb.h>
#include <Functions/Graphics.h>


namespace BSGraphics
{
Renderer* Renderer::Get() noexcept
{
    POINTER_SKYRIMSE(Renderer, s_renderer, 411393);
    return s_renderer.Get();
}

bool RendererWindow::IsForeground()
{
    return GetForegroundWindow() == hWnd;
}
} // namespace BSGraphics
