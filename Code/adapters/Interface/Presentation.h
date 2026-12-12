#pragma once

namespace BSGraphics
{
struct Renderer;
struct RendererInitOSData;
} // namespace BSGraphics
struct IDXGISwapChain; // NOLINT(cppcoreguidelines-virtual-class-destructor): Windows COM interface

namespace Coop::Native
{
// One renderer for the lifetime of the plugin, including menus and loading screens.
class Presentation
{
  public:
    using Attach = bool (*)(IDXGISwapChain*, bool aArrangeWindows);
    using Draw = void (*)();

    // The renderer draws before the cursor, then skips its end-of-frame draw on that frame.
    Presentation(Attach aAttach, Draw aCursorDisplay, Draw aRender) noexcept
        : m_attach(aAttach), m_cursorDisplay(aCursorDisplay), m_render(aRender)
    {
    }
    static void Prepare(BSGraphics::RendererInitOSData& aOS) noexcept;
    void Created(BSGraphics::Renderer& aRenderer);
    void CursorDisplay();
    void Render();

  private:
    [[nodiscard]] bool Ready();
    Attach m_attach;
    Draw m_cursorDisplay;
    Draw m_render;
    bool m_attached{};
};
} // namespace Coop::Native
