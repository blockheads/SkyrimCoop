#pragma once
#include <memory>
#include <utility>

namespace Coop
{
// Only for plugin globals whose destructors call Skyrim, release render resources or wait on
// a worker. On process termination other threads have stopped and those services may be gone.
// Normal resets and FreeLibrary still run the full destructor.
struct PluginDelete
{
    // Set by the plugin DLL in DllMain. The resident loader and vanilla harness link no PluginOwner globals.
    static inline bool terminating{};

    template <class T> void operator()(T* apValue) const noexcept
    {
        if (!terminating)
            std::default_delete<T>{}(apValue);
    }
};

template <class T> using PluginOwner = std::unique_ptr<T, PluginDelete>;

template <class T, class... Args> [[nodiscard]] PluginOwner<T> MakePluginOwner(Args&&... aArgs)
{
    return PluginOwner<T>{new T(std::forward<Args>(aArgs)...)};
}
} // namespace Coop
