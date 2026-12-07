#pragma once

#include <windows.h>

#include <array>
#include <concepts>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>
#include <Hooks/Memory.h>
#include <VersionDb.h>

namespace Hooks
{
    // Told of every observed hook call, with the hook's name and its first argument (for a member
    // hook, the object it runs on), before the hook runs. The client records them as crash
    // breadcrumbs. Set it before hooks are added; hooks the filter refuses (very frequent ones)
    // are not observed.
    using HookObserver = void (*)(const char* acpHookName, const void* apFirstArgument);
    using HookObserverFilter = bool (*)(const char* acpHookName);
    void SetHookObserver(HookObserver aObserver, HookObserverFilter aFilter) noexcept;

    struct FunctionHook
    {
        FunctionHook() noexcept;
        explicit FunctionHook(void** appSystemFunction, void* apHookFunction, const char* acpName = nullptr) noexcept;
        ~FunctionHook() noexcept;
        FunctionHook(const FunctionHook& acRhs) = delete;
        FunctionHook(FunctionHook&& aRhs) noexcept;
        FunctionHook& operator=(const FunctionHook& acRhs) = delete;
        FunctionHook& operator=(FunctionHook&& aRhs) noexcept;

    protected:

        friend class FunctionHookManager;

        void** m_ppDetourFunction;
        void* m_pSystemFunction;
        void* m_pHookFunction;
        const char* m_pName;
    };

    class FunctionHookManager
    {
    public:

        FunctionHookManager(const FunctionHookManager&) = delete;
        FunctionHookManager(FunctionHookManager&&) = delete;

        FunctionHookManager& operator=(const FunctionHookManager&) = delete;
        FunctionHookManager& operator=(FunctionHookManager&&) = delete;

        void InstallDelayedHooks() noexcept;
        void UninstallHooks() noexcept;
        // Disables and removes every hook and puts the import tables back (hot reload unloads
        // the plugin; UninstallHooks leaves the hooks in place for process exit).
        void RemoveAllHooks() noexcept;

        void Add(FunctionHook aFunctionHook, bool aDelayed = false) noexcept;
        // Adds an opt-in layer after ordinary hooks are installed. An existing
        // hook keeps its entry point; this layer wraps its original trampoline.
        bool AddChained(FunctionHook aFunctionHook) noexcept;
        // A probe: the engine function runs as before, but every call is reported to the hook
        // observer first (name, first argument). False when it cannot be hooked (already hooked
        // by MinHook, say) or there is no observer.
        bool AddProbe(void* apFunction, const char* acpName) noexcept;
        // Logs, once each, our hooks whose first bytes another plugin rewrote after us, and whose patch that is:
        // ours still runs only if it relocated our jump (re/systems/hook-coexistence.md).
        void ReportPatchedOver() noexcept;

        template<class T, class U>
            requires std::same_as<T, U>
        void Add(T** aSystemFunction, U* aHookFunction, bool aDelayed = false, const char* acpName = nullptr) noexcept
        {
            Add(FunctionHook(reinterpret_cast<void**>(aSystemFunction), reinterpret_cast<void*>(aHookFunction), acpName), aDelayed);
        }

        static FunctionHookManager& GetInstance() noexcept
        {
            static FunctionHookManager s_instance;
            return s_instance;
        }

    private:

        FunctionHookManager() noexcept;
        ~FunctionHookManager() noexcept;

        void RememberHead(void* apFunction) noexcept;

        std::vector<FunctionHook> m_delayedHooks;
        std::vector<FunctionHook> m_installedHooks;
        // Each hooked function's first bytes as our jump left them; empty once reported.
        std::unordered_map<void*, std::array<uint8_t, 5>> m_heads;
    };

    // Points *appFunction at the engine function with Address Library ID Id, for a hook added later (HOOK).
    template<uint32_t Id, class T> void Resolve(T** appFunction) noexcept
    {
        static VersionDbPtr<T> s_function(Id);
        *appFunction = s_function.Get();
    }

    // Resolve an Address Library ID and keep the original hook name for crash breadcrumbs.
    template<uint32_t Id, class T, class U>
        requires std::same_as<T, U>
    void Hook(T** appSystemFunction, U* apHookFunction, const char* acpName, bool aDelayed = true) noexcept
    {
        Resolve<Id>(appSystemFunction);
        FunctionHookManager::GetInstance().Add(appSystemFunction, apHookFunction, aDelayed, acpName);
    }

    template<class Sig>
    struct Trampoline;

    template<class Ret, class... Args>
    struct Trampoline<Ret(Args...)>
    {
        using Fn = Ret (*)(Args...);
        Fn m_fn = nullptr;

        Ret operator()(Args... aArgs) const
        {
            return m_fn(std::forward<Args>(aArgs)...);
        }

        explicit operator bool() const noexcept { return m_fn != nullptr; }
        Fn* Slot() noexcept { return &m_fn; }
    };

    template<uint32_t Id, class Ret, class... Args>
    void Resolve(Trampoline<Ret(Args...)>& aTrampoline) noexcept
    {
        Resolve<Id>(aTrampoline.Slot());
    }

    template<uint32_t Id, class Ret, class... Args>
    void Hook(Trampoline<Ret(Args...)>& aTrampoline, Ret (*apHookFunction)(Args...), const char* acpName, bool aDelayed = true) noexcept
    {
        Resolve<Id>(aTrampoline.Slot());
        FunctionHookManager::GetInstance().Add(aTrampoline.Slot(), apHookFunction, aDelayed, acpName);
    }
}

#define HOOK(systemFunction, hookFunction) Hooks::FunctionHookManager::GetInstance().Add(systemFunction, hookFunction, true, #hookFunction)
#define HOOK_IMMEDIATE(systemFunction, hookFunction) Hooks::FunctionHookManager::GetInstance().Add(systemFunction, hookFunction, false, #hookFunction)

#define HOOK_ID(id, systemFunction, hookFunction) Hooks::Hook<id>(systemFunction, hookFunction, #hookFunction)
#define HOOK_ID_IMMEDIATE(id, systemFunction, hookFunction) Hooks::Hook<id>(systemFunction, hookFunction, #hookFunction, false)

#define HOOK_COMMIT Hooks::FunctionHookManager::GetInstance().InstallDelayedHooks();

#define EMPTY_HOOK_PLACEHOLDER \
__nop(); \
__nop(); \
__nop(); \
__nop(); \
__nop(); \
__nop(); \
__nop(); \
__nop(); \
__nop(); \
__nop(); \
__nop(); \
__nop(); \
__nop(); \
__nop(); \
__nop(); \
__nop();
