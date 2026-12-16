#include "BSGraphics/BSGraphicsRenderer.h"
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
} // namespace BSGraphics
