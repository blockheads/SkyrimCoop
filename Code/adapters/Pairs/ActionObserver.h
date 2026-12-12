#pragma once
#if COOP_TEST_HARNESS
#include <atomic>

struct TESActionData;
namespace Coop::Native
{
// Both 38949 and the direct 38953 on a granted pair can finish an action.
using ActionObserver = void (*)(TESActionData&);
inline std::atomic<ActionObserver> g_actionObserver{};
} // namespace Coop::Native
#endif
