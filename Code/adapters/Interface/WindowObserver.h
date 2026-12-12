#pragma once
#include <atomic>
#include <windows.h>

namespace Coop::Native::Presentation
{
using WindowObserver = void (*)(HWND, const char*) noexcept;
extern std::atomic<WindowObserver> g_windowObserver;
} // namespace Coop::Native::Presentation
