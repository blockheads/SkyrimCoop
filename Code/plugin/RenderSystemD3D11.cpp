
#include <RenderSystemD3D11.h>

#include <Ui/UiService.h>

#include <d3d11.h>

RenderSystemD3D11::RenderSystemD3D11(UiService& aUiService)
    : m_pSwapChain(nullptr)
    , m_uiService(aUiService)
{
}

HWND RenderSystemD3D11::GetWindow() const
{
    DXGI_SWAP_CHAIN_DESC desc{};
    desc.OutputWindow = nullptr;

    if (m_pSwapChain)
        m_pSwapChain->GetDesc(&desc);

    return desc.OutputWindow;
}

IDXGISwapChain* RenderSystemD3D11::GetSwapChain() const
{
    return m_pSwapChain;
}

// Tiles a second game's window and console beside the first (the test games).
static void ArrangeGameWindows(HWND aThisWindow) noexcept
{
    // This function conveniently arranges multiple game windows (multi-monitor window rearrangement is
    // not implemented)
    const uint32_t screenWidth = GetSystemMetrics(SM_CXSCREEN);
    const uint32_t screenHeight = GetSystemMetrics(SM_CYSCREEN);
    RECT rect{};
    GetWindowRect(aThisWindow, &rect);
    const uint32_t gameWindowWidth = rect.right - rect.left;
    const uint32_t gameWindowHeight = rect.bottom - rect.top;

    const bool shouldArrangeWindows = (static_cast<float>(gameWindowWidth) / screenWidth) < 0.76f;
    if (!shouldArrangeWindows)
        return; // Too little room for that

    SetWindowPos(GetConsoleWindow(), nullptr, 0, gameWindowHeight, 0, 0, SWP_NOSIZE);

    CreateMutexA(0, FALSE, "SkyrimTogetherWindowMutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS)
    {
        // One game instance is already open, arrange secondary game window...
        const bool arrangeSideBySide = (static_cast<float>(gameWindowWidth) / screenWidth) <= 0.51f;

        RECT conRect{};
        GetWindowRect(GetConsoleWindow(), &conRect);
        const uint32_t conY = arrangeSideBySide ? gameWindowHeight : 0;
        const uint32_t conX = arrangeSideBySide ? (gameWindowWidth - 16) : screenWidth - (conRect.right - conRect.left);
        SetWindowPos(GetConsoleWindow(), nullptr, conX, conY, 0, 0, SWP_NOSIZE);

        const uint32_t x = arrangeSideBySide ? (gameWindowWidth - 16) : (screenWidth - gameWindowWidth);
        const uint32_t y = arrangeSideBySide ? 0 : (screenHeight - gameWindowHeight - 48);
        SetWindowPos(aThisWindow, nullptr, x, y, 0, 0, SWP_NOSIZE);
    }
}

void RenderSystemD3D11::OnDeviceCreation(IDXGISwapChain* apSwapChain, bool aArrangeWindows)
{
    m_pSwapChain = apSwapChain;

    m_uiService.Create(apSwapChain);
    // Not again after a hot reload: its "another game is open" mutex is our own process's by then,
    // and it would move this window to the second game's place.
    if (aArrangeWindows)
        ArrangeGameWindows(GetWindow());
}

void RenderSystemD3D11::OnRender()
{
    // Also on the loading screen's thread (0x1406E4C20): no World here.
    if (!m_uiUnderCursor)
        m_uiService.Render();
    m_uiUnderCursor = false;
}

void RenderSystemD3D11::OnCursorDisplay()
{
    m_uiService.Render();
    m_uiUnderCursor = true;
}

