#include <Intercepts/Observers.h>
#include <adapters/Pairs/ActionObserver.h>

namespace Hooks
{
std::atomic<SwingObserver> g_swingObserver{};
std::atomic<GraphObserver> g_eventObserver{};
std::atomic<HudObserver> g_hudObserver{};
std::atomic<InputObserver> g_inputObserver{};
std::atomic<const QuestTrace*> g_questObserver{};
std::atomic<const ConsoleTrace*> g_consoleObserver{};
} // namespace Hooks

namespace Coop::Native
{
std::atomic<ActionObserver> g_actionObserver{};
} // namespace Coop::Native
