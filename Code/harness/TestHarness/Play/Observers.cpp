#include <Intercepts/Observers.h>
#include <Play/OnlineObserver.h>
#include <TestHarness/Play/ClipProbe.h>
#include <TestHarness/Play/SessionProbe.h>
#include <adapters/Animation/GraphObserver.h>
#include <Ui/LayoutObserver.h>
#include <adapters/Diagnostics/Outcomes.h>
#include <adapters/Interface/WindowObserver.h>
#include <adapters/Pairs/ActionObserver.h>
#include <adapters/Physics/WriteObserver.h>
#include <TestHarness/Play/BodyReads.h>

namespace Hooks
{
std::atomic<ChangeObserver> g_changeObserver{};
std::atomic<SwingObserver> g_swingObserver{};
std::atomic<GraphObserver> g_eventObserver{};
std::atomic<HudObserver> g_hudObserver{};
std::atomic<InputObserver> g_inputObserver{};
std::atomic<const QuestTrace*> g_questObserver{};
std::atomic<const ConsoleTrace*> g_consoleObserver{};
} // namespace Hooks

namespace Coop::Runtime
{
std::atomic<OnlineObserver> g_onlineObserver{&TestHarness::ObserveSteam};
} // namespace Coop::Runtime

namespace Coop::Native
{
std::atomic<ClipObserver> g_clipObserver{&TestHarness::WatchClipReader};
std::atomic<ActionObserver> g_actionObserver{};
std::atomic<const OutcomeObserver*> g_outcomeObserver{};
std::atomic<BodyWriteObserver> g_bodyWriteObserver{&TestHarness::Bodies::ObserveWrite};
} // namespace Coop::Native

namespace Ui
{
std::atomic<LayoutObserver> g_layoutObserver{};
} // namespace Ui

namespace Coop::Native::Presentation
{
namespace
{
// Tile the test games once, when their windows are created. Reattaching never moves them.
void ArrangeWindows(HWND aWindow, const char* apClass) noexcept
{
    RECT game{};
    const int cScreenWidth = GetSystemMetrics(SM_CXSCREEN);
    if (!aWindow || !GetWindowRect(aWindow, &game) || cScreenWidth <= 0)
        return;
    const int cWidth = game.right - game.left;
    const int cHeight = game.bottom - game.top;
    if (cWidth * 100 >= cScreenWidth * 76)
        return;

    HWND other = FindWindowA(apClass, nullptr);
    if (other == aWindow)
        other = FindWindowExA(nullptr, aWindow, apClass, nullptr);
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
} // namespace

std::atomic<WindowObserver> g_windowObserver{&ArrangeWindows};
} // namespace Coop::Native::Presentation
