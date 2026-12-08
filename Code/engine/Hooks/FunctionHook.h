#pragma once

#include <windows.h>

#include <array>
#include <concepts>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>
#include <Hooks/Memory.h>
#include <EngineFunction.h>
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
        bool AddChained(FunctionHook aHook) noexcept;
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

    template<class Sig>
    struct Trampoline;

    // The engine's own function behind a hook: what the hook calls to run it.
    template<class Ret, class... Args>
    struct Trampoline<Ret(Args...)>
    {
        using Fn = Ret (*)(Args...);
        Fn m_fn = nullptr;

        // Inlined even unoptimized: a hook's frame sits right on the engine's (LockOrder::IgnoreFrames sees it).
        __forceinline Ret operator()(Args... aArgs) const
        {
            return m_fn(std::forward<Args>(aArgs)...);
        }

        explicit operator bool() const noexcept { return m_fn != nullptr; }
        Fn* Slot() noexcept { return &m_fn; }
    };

    // The trampoline of the engine function with Address Library ID Id, typed by its signature (Engine::Signature).
    template<uint32_t Id>
    struct TrampolineOf : Trampoline<Engine::SignatureOf<Id>>
    {
        static constexpr uint32_t kId = Id;
    };

    // Points aTrampoline at its engine function, for a hook added later (HOOK) or a chained one.
    template<uint32_t Id, uint32_t TrampolineId>
    void Resolve(TrampolineOf<TrampolineId>& aTrampoline) noexcept
    {
        static_assert(Id == TrampolineId, "a trampoline resolved under another ID than its own");
        *aTrampoline.Slot() = Engine::Function<Id>{}.Get();
    }

    // A trampoline several IDs of one signature share (a helper runs either): typed by the ID it is hooked under.
    template<uint32_t Id>
    void Resolve(Trampoline<Engine::SignatureOf<Id>>& aTrampoline) noexcept
    {
        *aTrampoline.Slot() = Engine::Function<Id>{}.Get();
    }

    template<uint32_t Id, class THook>
    void Hook(Trampoline<Engine::SignatureOf<Id>>& aTrampoline, THook* apHook, const char* acpName, bool aDelayed = true) noexcept
    {
        static_assert(std::same_as<THook, Engine::SignatureOf<Id>>, "a hook whose type is not its ID's signature (Code/engine/Functions/)");
        Resolve<Id>(aTrampoline);
        FunctionHookManager::GetInstance().Add(aTrampoline.Slot(), apHook, aDelayed, acpName);
    }

    // Hooks ID Id: aHook runs in its place, aTrampoline runs the engine's. Both have Id's signature.
    template<uint32_t Id, uint32_t TrampolineId, class THook>
    void Hook(TrampolineOf<TrampolineId>& aTrampoline, THook* apHook, const char* acpName, bool aDelayed = true) noexcept
    {
        static_assert(Id == TrampolineId, "a hook installed under another ID than its trampoline's");
        static_assert(std::same_as<THook, Engine::SignatureOf<Id>>, "a hook whose type is not its ID's signature (Code/engine/Functions/)");
        Resolve<Id>(aTrampoline);
        FunctionHookManager::GetInstance().Add(aTrampoline.Slot(), apHook, aDelayed, acpName);
    }

    // Hooks while the game runs (MinHook, at once), for a hook the harness adds on demand; false when it cannot.
    [[nodiscard]] bool InstallNow(void* apTarget, void* apHook, void** appOriginal) noexcept;

    template<uint32_t Id, uint32_t TrampolineId, class THook>
    [[nodiscard]] bool HookNow(TrampolineOf<TrampolineId>& aTrampoline, THook* apHook) noexcept
    {
        static_assert(Id == TrampolineId, "a hook installed under another ID than its trampoline's");
        static_assert(std::same_as<THook, Engine::SignatureOf<Id>>, "a hook whose type is not its ID's signature (Code/engine/Functions/)");
        return InstallNow(reinterpret_cast<void*>(Engine::Function<Id>{}.Get()), reinterpret_cast<void*>(apHook),
                          reinterpret_cast<void**>(aTrampoline.Slot()));
    }

    // Chains aHook beneath the hook already on ID Id (AddChained); false when it cannot.
    template<uint32_t Id, uint32_t TrampolineId, class THook>
    [[nodiscard]] bool Chain(TrampolineOf<TrampolineId>& aTrampoline, THook* apHook, const char* acpName) noexcept
    {
        static_assert(Id == TrampolineId, "a hook chained under another ID than its trampoline's");
        static_assert(std::same_as<THook, Engine::SignatureOf<Id>>, "a hook whose type is not its ID's signature (Code/engine/Functions/)");
        Resolve<Id>(aTrampoline);
        return FunctionHookManager::GetInstance().AddChained(
            FunctionHook(reinterpret_cast<void**>(aTrampoline.Slot()), reinterpret_cast<void*>(apHook), acpName));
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
