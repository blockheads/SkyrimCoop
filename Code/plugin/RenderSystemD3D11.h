#pragma once

#include <NoCopyMove.h>


struct UiService;
struct IDXGISwapChain; // NOLINT(cppcoreguidelines-virtual-class-destructor): a COM interface, as Windows declares it

/**
 * @brief Runs the renderer for D3D11.
 */
struct RenderSystemD3D11
{
    explicit RenderSystemD3D11(UiService& aUiService);
    ~RenderSystemD3D11() = default;

    NO_COPY_MOVE(RenderSystemD3D11);

    [[nodiscard]] HWND GetWindow() const;

    // to make yamashi mad
    // The game created its device (aArrangeWindows: tile the test games' windows), or a hot
    // reloaded DLL found it already made (its windows were arranged by the first load).
    void OnDeviceCreation(IDXGISwapChain* apSwapChain, bool aArrangeWindows = true);
    void OnRender();
    // The Cursor Menu is about to draw: our UI goes under it, and not again this frame.
    void OnCursorDisplay();

private:
    IDXGISwapChain* m_pSwapChain{nullptr};
    bool m_uiUnderCursor = false;
    UiService& m_uiService;
};

