#pragma once
#include <atomic>

namespace Rml
{
class Context;
}

namespace Ui
{
// Only the render thread may inspect the live document after layout.
using LayoutObserver = void (*)(Rml::Context&);
extern std::atomic<LayoutObserver> g_layoutObserver;
} // namespace Ui
