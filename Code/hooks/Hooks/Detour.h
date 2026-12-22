#pragma once

#include <BSCore/LockOrder.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/HookName.h>
#include <Hooks/SkseBranchPatch.h>
#include <spdlog/spdlog.h>
#include <type_traits>
#include <utility>

namespace Hooks
{
// The address library ID determines both signatures. Only the intercept can invoke the original. A hook whose engine
// function ends in jumps to others names them in kRunsIn: their frames stand for it on a stack.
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
    static R Real(A... aArgs)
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
    const auto* hook = reinterpret_cast<const void*>(&T::Hook);
    LockOrder::Forwards(hook, reinterpret_cast<const void*>(Engine::Function<T::kId>{}.Get()));
    if constexpr (requires { T::kRunsIn; })
        for (const auto id : T::kRunsIn)
            LockOrder::Forwards(hook, VersionDb::Get().FindAddressById(id));
    Hook<T::kId>(Site::s_real, &T::Hook, Detail::NameOf<T>());
}
} // namespace Hooks
