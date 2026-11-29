#pragma once

#include <NoCopyMove.h>


struct ImguiService;
struct UiService;
struct IDXGISwapChain;

/**
 * @brief Runs the renderer for D3D11.
 */
struct RenderSystemD3D11
{
    RenderSystemD3D11(ImguiService& aImguiService, UiService& aUiService);
    ~RenderSystemD3D11() = default;

    NO_COPY_MOVE(RenderSystemD3D11);

    [[nodiscard]] HWND GetWindow() const;
    [[nodiscard]] IDXGISwapChain* GetSwapChain() const;

    // to make yamashi mad
    // The game created its device (aArrangeWindows: tile the test games' windows), or a hot
    // reloaded DLL found it already made (its windows were arranged by the first load).
    void OnDeviceCreation(IDXGISwapChain* apSwapChain, bool aArrangeWindows = true);
    void OnRender();
    // The Cursor Menu is about to draw: our UI goes under it, and not again this frame.
    void OnCursorDisplay();

private:
    IDXGISwapChain* m_pSwapChain;
    bool m_uiUnderCursor = false;
    ImguiService& m_imguiService;
    UiService& m_uiService;
};

