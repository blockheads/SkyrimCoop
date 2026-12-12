#include <BSGraphics/BSGraphicsRenderer.h>
#include <BSInput/InputEvent.h>
#include <Interface/FxDelegateArgs.h>
#include <Interface/IMenu.h>
#include <Interface/MenuCursor.h>
#include <Interface/UI.h>
#include <Main.h>
#include <Misc/BSFixedString.h>
#include <adapters/Interface/Presentation.h>
#include <limits>
#include <utility>

namespace Coop::Native::Presentation
{
namespace
{
constexpr char kWindowClass[] = "SkyrimCoop";

#if COOP_TEST_HARNESS
// Tile the test games once, when their windows are created. Reattaching never moves them.
void ArrangeWindows(HWND aWindow) noexcept
{
    RECT game{};
    const int cScreenWidth = GetSystemMetrics(SM_CXSCREEN);
    if (!aWindow || !GetWindowRect(aWindow, &game) || cScreenWidth <= 0)
        return;
    const int cWidth = game.right - game.left;
    const int cHeight = game.bottom - game.top;
    if (cWidth * 100 >= cScreenWidth * 76)
        return;

    HWND other = FindWindowA(kWindowClass, nullptr);
    if (other == aWindow)
        other = FindWindowExA(nullptr, aWindow, kWindowClass, nullptr);
    const bool cSideBySide = cWidth * 100 <= cScreenWidth * 51;
    const int cLeft = cSideBySide ? cWidth - 16 : cScreenWidth - cWidth;
    constexpr UINT cFlags = SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER;
    if (other)
    {
        const int cTop = cSideBySide ? 0 : GetSystemMetrics(SM_CYSCREEN) - cHeight - 48;
        SetWindowPos(aWindow, nullptr, cLeft, cTop, 0, 0, cFlags);
    }
    RECT console{};
    if (const auto window = GetConsoleWindow(); window && GetWindowRect(window, &console))
    {
        const int cConsoleLeft = cSideBySide ? cLeft : cScreenWidth - (console.right - console.left);
        SetWindowPos(window, nullptr, other ? cConsoleLeft : 0, other && !cSideBySide ? 0 : cHeight, 0, 0, cFlags);
    }
}
#endif
} // namespace

void Prepare(BSGraphics::RendererInitOSData& aOS) noexcept
{
    aOS.hIcon = nullptr;
    aOS.pClassName = kWindowClass;
}

Window Created(const BSGraphics::Renderer& acRenderer) noexcept
{
    const auto& cWindow = acRenderer.Data.RenderWindowA[0];
#if COOP_TEST_HARNESS
    ArrangeWindows(cWindow.hWnd);
#endif
    return {cWindow.hWnd, cWindow.pSwapChain};
}

Window ExistingWindow() noexcept
{
    const auto* pWindow = BSGraphics::GetMainWindow();
    return pWindow ? Window{pWindow->hWnd, pWindow->pSwapChain} : Window{};
}

bool PollDevices(HWND aGameWindow) noexcept
{
    return !aGameWindow || GetForegroundWindow() == aGameWindow;
}

bool RequestClose(HWND aGameWindow, HWND aClosing) noexcept
{
    // WinMain (36544) can run one more frame before checking quitGame. Keep the swap chain alive.
    if (!aGameWindow || aGameWindow != aClosing)
        return false;
    auto* pMain = Main::Get();
    if (!pMain)
        return false;
    pMain->quitGame = true;
    return true;
}

std::optional<Button> NextButton(const InputEvent*& apEvent) noexcept
{
    while (apEvent)
    {
        const auto* pEvent = std::exchange(apEvent, apEvent->pNext);
        if (pEvent->eventType != InputEvent::kButton ||
            (pEvent->device != InputEvent::kKeyboard && pEvent->device != InputEvent::kMouse))
            continue;
        const auto* pButton = reinterpret_cast<const ButtonEvent*>(pEvent);
        return Button{pEvent->device == InputEvent::kMouse, pButton->idCode, pButton->IsPress(), pButton->IsRelease()};
    }
    return std::nullopt;
}

Menus ReadMenus(bool aReadCursor) noexcept
{
    Menus menus;
    auto* pUI = UI::Get();
    if (!pUI || pUI->closingAllMenus || (pUI->menuStack.length && !pUI->menuStack.data))
        return menus;

    static const BSFixedString s_hud("HUD Menu");
    menus.menuSystemVisible = pUI->menuSystemVisible;
    menus.hudOpen = pUI->GetMenuOpen(s_hud);
    const auto* pHud = menus.hudOpen ? pUI->FindMenuByName(s_hud) : nullptr;
    menus.onlyHudOpen = pHud != nullptr;
    const auto& cStack = pUI->menuStack;
    for (uint32_t i = 0; i < cStack.length; ++i)
    {
        const auto* pMenu = cStack[i];
        if (pMenu == pHud)
            continue;
        menus.onlyHudOpen = false;
        if (pMenu && (pMenu->uiMenuFlags &
                      (IMenu::kPausesGame | IMenu::kUsesMenuContext | IMenu::kModal | IMenu::kApplicationMenu)))
            menus.blockingMenu = true;
    }

    if (aReadCursor)
    {
        static const BSFixedString s_cursor("Cursor Menu");
        const auto valid = [](float aPosition) {
            return aPosition >= 0.f && double(aPosition) <= std::numeric_limits<int>::max();
        };
        const auto* pCursor = MenuCursor::Get();
        if (pCursor && pUI->GetMenuOpen(s_cursor) && valid(pCursor->cursorPosX) && valid(pCursor->cursorPosY))
            menus.cursor = Cursor{int(pCursor->cursorPosX), int(pCursor->cursorPosY)};
    }

    menus.movieReady = pHud && pHud->uiMovie;
    if (menus.movieReady)
    {
        // Read the HUD mode's health clip, outside the meter's full-health fade.
        const auto read = [pHud](const char* acpPath) -> std::optional<bool> {
            GFxValue value{};
            if (pHud->uiMovie->GetVariable(&value, acpPath) && (value.type & GFxValue::kTypeMask) == GFxValue::kBoolean)
                return value.value.boolean;
            return std::nullopt;
        };
        menus.rootVisible = read("_root._visible");
        menus.hudClipVisible = read("_root.HUDMovieBaseInstance._visible");
        menus.healthClipVisible = read("_root.HUDMovieBaseInstance.Health._visible");
    }
    return menus;
}
} // namespace Coop::Native::Presentation
