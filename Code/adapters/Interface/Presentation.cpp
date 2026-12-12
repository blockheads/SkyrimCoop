#include <BSGraphics/BSGraphicsRenderer.h>
#include <adapters/Interface/Presentation.h>

namespace Coop::Native
{
void Presentation::Prepare(BSGraphics::RendererInitOSData& aOS) noexcept
{
    aOS.hIcon = nullptr;
    aOS.pClassName = "Skyrim Together";
}

void Presentation::Created(BSGraphics::Renderer& aRenderer)
{
    auto* pChain = aRenderer.Data.RenderWindowA[0].pSwapChain;
    m_attached = pChain && m_attach && m_attach(pChain, true);
}

bool Presentation::Ready()
{
    // A reloaded plugin missed device creation. Reuse the engine's window without moving it.
    if (!m_attached)
    {
        const auto* pWindow = BSGraphics::GetMainWindow();
        m_attached = pWindow && pWindow->pSwapChain && m_attach && m_attach(pWindow->pSwapChain, false);
    }
    return m_attached;
}

void Presentation::CursorDisplay()
{
    if (m_cursorDisplay && Ready())
        m_cursorDisplay();
}

void Presentation::Render()
{
    if (m_render && Ready())
        m_render();
}
} // namespace Coop::Native
