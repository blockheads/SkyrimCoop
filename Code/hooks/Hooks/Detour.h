#pragma once

#include <Hooks/FunctionHook.h>
#include <Hooks/HookName.h>
#include <Hooks/SkseBranchPatch.h>
#include <spdlog/spdlog.h>
#include <type_traits>
#include <utility>

namespace Hooks
{
// The address library ID determines both signatures. Only the intercept can invoke the original.
template <uint32_t Id, class Signature = Engine::SignatureOf<Id>> struct Detour;

template <uint32_t Id, class R, class... A> struct Detour<Id, R(A...)>
{
    static constexpr uint32_t kId = Id;
    static constexpr bool kRecorded = true;

    [[nodiscard]] static bool Installed() noexcept
    {
        return FunctionHookManager::GetInstance().Installed(s_real.Slot());
    }

  protected:
    // Keep the hook frame next to its caller for LockOrder::IgnoreFrames.
    __forceinline static R Real(A... aArgs)
    {
        return s_real(std::forward<A>(aArgs)...);
    }

  private:
    static inline TrampolineOf<Id> s_real;
    static inline Engine::SignatureOf<Id>* s_installed{};
    template <class T> friend void Install() noexcept;
};

template <class T> void Install() noexcept
{
    using Site = Detour<T::kId>;
    static_assert(std::is_base_of_v<Site, T>);
    static_assert(std::is_same_v<decltype(&T::Hook), Engine::SignatureOf<T::kId>*>,
                  "Hook must have its ID's signature from Code/engine/Functions");
    if (PatchesSuppressed())
        return Resolve<T::kId>(Site::s_real);
    if (Site::s_installed)
    {
        if (Site::s_installed != &T::Hook)
            spdlog::error("Hooks: address {} already has an intercept", T::kId);
        return;
    }
    Site::s_installed = &T::Hook;
    Hook<T::kId>(Site::s_real, &T::Hook, Detail::NameOf<T>());
}

template <class T> const void* EntryOf() noexcept
{
    return reinterpret_cast<const void*>(&T::Hook);
}
} // namespace Hooks
