#pragma once

#include <ActorTokens.h>
#include <Hooks/FunctionHook.h>
#include <Hooks/SkseBranchPatch.h>

#include <intrin.h>

#include <array>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>

// One hook per engine function, a struct per hook (docs/design/ownership.md, phase 5). The ID is written once, on the
// struct's base; Install<T>() checks T::Hook against that ID's signature at compile time. Skyrim's own function is the
// base's protected Real: only that hook's body runs it.
//
// Split by its actor's side: Code/engine/Copy/ answers for a copy, a feature's file for an actor this game simulates,
// Skyrim's own runs for a side with nothing installed. A side's Hook has the signature with the actor's Actor* replaced
// by its token.
//     struct Equip : Hooks::OnCopy<38929>   { static void* Hook(EquipManager*, CopyRef, TESForm*, EquipData*); };
//     struct Equip : Hooks::OnOwned<38929>  { static void* Hook(EquipManager*, OwnedRef, TESForm*, EquipData*); };
//     Hooks::Install<Equip>();   // in each file's Hooks::Initializer
// The actor is the first Actor* argument, else the first TESObjectREFR* (any reference: a non-actor has no side).
// Also: CopyCause<Id> (a copy as the call's second actor, on this game's actor; true refuses), OnNotCopy<Id> (every call
// but a copy's, the plain arguments), Before<Id> (the plain arguments, before either side; true refuses) and Detour<Id>
// (a hook not split by side, the engine's own signature).
namespace Hooks
{
namespace SidesDetail
{
inline constexpr std::size_t kNone = static_cast<std::size_t>(-1);

// The position of the aNth Actor* (or const Actor*) among a signature's arguments; the subject: the first Actor*, else
// the first TESObjectREFR*.
template <class Sig> struct Parts;
template <class R, class... A> struct Parts<R(A...)>
{
    static constexpr std::size_t Actor(std::size_t aNth) noexcept
    {
        constexpr std::array<bool, sizeof...(A)> cIsActor{(std::is_same_v<A, ::Actor*> || std::is_same_v<A, const ::Actor*>)...};
        for (std::size_t i = 0; i < cIsActor.size(); ++i)
            if (cIsActor[i] && aNth-- == 0)
                return i;
        return kNone;
    }

    static constexpr std::size_t Subject() noexcept
    {
        constexpr std::array<bool, sizeof...(A)> cIsReference{(std::is_same_v<A, ::TESObjectREFR*> || std::is_same_v<A, const ::TESObjectREFR*>)...};
        for (std::size_t i = 0; Actor(0) == kNone && i < cIsReference.size(); ++i)
            if (cIsReference[i])
                return i;
        return Actor(0);
    }
};

inline std::optional<ActorSide> SideOfArgument(const ::Actor* apActor) noexcept
{
    return SideOf(const_cast<::Actor*>(apActor));
}

inline std::optional<ActorSide> SideOfArgument(const ::TESObjectREFR* apReference) noexcept
{
    return SideOfReference(const_cast<::TESObjectREFR*>(apReference));
}

// R(A...) with the argument at I made TI and the one at J made TJ.
template <class R, class Args, class Seq, std::size_t I, class TI, std::size_t J, class TJ> struct Replaced;
template <class R, class... A, std::size_t... N, std::size_t I, class TI, std::size_t J, class TJ>
struct Replaced<R, std::tuple<A...>, std::index_sequence<N...>, I, TI, J, TJ>
{
    using Type = R(std::conditional_t<N == I, TI, std::conditional_t<N == J, TJ, A>>...);
};

template <bool cIsI, bool cIsJ, class TI, class TJ, class U> decltype(auto) Pick(TI& aI, TJ& aJ, U& aArg) noexcept
{
    if constexpr (cIsI)
        return aI;
    else if constexpr (cIsJ)
        return aJ;
    else
        return aArg;
}

// Calls apFn with the arguments, those at I and J replaced by aI and aJ.
// Inlined into Run: a split hook's own frames are Run and its side's Hook (LockOrder::IgnoreFrames).
template <std::size_t I, std::size_t J, class Fn, class TI, class TJ, class... A>
__forceinline decltype(auto) CallWith(Fn* apFn, TI aI, TJ aJ, A&... aArgs) noexcept
{
    auto args = std::tie(aArgs...);
    return [&]<std::size_t... N>(std::index_sequence<N...>) __attribute__((always_inline)) -> decltype(auto) {
        return apFn(Pick<N == I, N == J>(aI, aJ, std::get<N>(args))...);
    }(std::index_sequence_for<A...>{});
}

template <uint32_t Id, class Sig = Engine::SignatureOf<Id>> class Split;
template <class T> struct Installer;
} // namespace SidesDetail

template <uint32_t Id, class Sig = Engine::SignatureOf<Id>> struct HookBase;
template <class T> const void* EntryOf() noexcept;

// What every hook's base gives its Hook: Real, Skyrim's own function, and Caller, where the engine called it from.
template <uint32_t Id, class R, class... A> struct HookBase<Id, R(A...)>
{
    static constexpr uint32_t kId = Id;

protected:
    __forceinline static R Real(A... aArgs) { return SidesDetail::Split<Id>::s_real(aArgs...); }
    [[nodiscard]] static const void* Caller() noexcept { return SidesDetail::Split<Id>::s_caller; }
};

// What a copy does in place of the engine's call (Code/engine/Copy/ only).
template <uint32_t Id> struct OnCopy : HookBase<Id>
{
};

// What an actor this game simulates does (a feature's file).
template <uint32_t Id> struct OnOwned : HookBase<Id>
{
};

// Every call that is not a copy's (an actor this game simulates, a reference that is not an actor, none): the plain
// arguments (a feature's file).
template <uint32_t Id> struct OnNotCopy : HookBase<Id>
{
};

// A copy as the cause of a call on this game's actor (Code/engine/Copy/ only): true refuses it.
template <uint32_t Id> struct CopyCause : HookBase<Id>
{
};

// Asked before either side, on the plain arguments: true refuses the call. Two at most per ID.
template <uint32_t Id> struct Before : HookBase<Id>
{
};

// A hook not split by side: Hook has the engine's own signature.
template <uint32_t Id> struct Detour : HookBase<Id>
{
};

namespace SidesDetail
{
// One detour per ID: Before, then the actor's side read once (SideOf), then its Hook, or Skyrim's own.
template <uint32_t Id, class R, class... A> class Split<Id, R(A...)>
{
    static constexpr std::size_t kActor = Parts<R(A...)>::Subject();
    static constexpr std::size_t kCause = Parts<R(A...)>::Actor(1);
    template <class Ret, std::size_t I, class TI, std::size_t J = kNone, class TJ = void>
    using With = Replaced<Ret, std::tuple<A...>, std::index_sequence_for<A...>, I, TI, J, TJ>::Type;

    using Copy = With<R, kActor, CopyRef>;
    using Owned = With<R, kActor, OwnedRef>;
    using Cause = With<bool, kActor, OwnedRef, kCause, CopyRef>;
    using Guard = bool(A...);

    static inline TrampolineOf<Id> s_real;
    static inline Copy* s_copy = nullptr;
    static inline Owned* s_owned = nullptr;
    static inline Cause* s_cause = nullptr;
    static inline R (*s_notCopy)(A...) = nullptr;
    static inline std::array<Guard*, 2> s_before{};
    static inline R (*s_installed)(A...) = nullptr;
    static inline thread_local void* s_caller = nullptr;

    static R Run(A... aArgs)
    {
        s_caller = _ReturnAddress();
        for (auto* pBefore : s_before)
            if (pBefore && pBefore(aArgs...))
                return R();
        auto args = std::tie(aArgs...);
        const auto cSide = SideOfArgument(std::get<kActor>(args));
        if (const auto* pCopy = cSide ? std::get_if<CopyRef>(&*cSide) : nullptr)
            return s_copy ? CallWith<kActor, kNone>(s_copy, *pCopy, 0, aArgs...) : s_real(aArgs...);
        if (s_notCopy)
            return s_notCopy(aArgs...);
        if (!cSide)
            return s_real(aArgs...);
        const OwnedRef cOwned = std::get<OwnedRef>(*cSide);
        if constexpr (kCause != kNone)
            if (s_cause)
                if (const auto cCause = SideOf(const_cast<::Actor*>(std::get<kCause>(args))))
                    if (const auto* pCause = std::get_if<CopyRef>(&*cCause); pCause && CallWith<kActor, kCause>(s_cause, cOwned, *pCause, aArgs...))
                        return R();
        return s_owned ? CallWith<kActor, kNone>(s_owned, cOwned, 0, aArgs...) : s_real(aArgs...);
    }

    // Puts apHook on the ID once; a split hook and a Detour on one ID refuse each other.
    static bool Put(R (*apHook)(A...), const char* acpName, bool aDelayed = true) noexcept
    {
        if (PatchesSuppressed())
        {
            Resolve<Id>(s_real); // Real still runs Skyrim's own
            return false;
        }
        if (s_installed && s_installed != apHook)
        {
            spdlog::error("Hooks: {} already holds another hook", acpName);
            return false;
        }
        if (!s_installed)
        {
            s_installed = apHook;
            Hook<Id>(s_real, apHook, acpName, aDelayed);
        }
        return true;
    }

    static const char* Name() noexcept
    {
        static const std::string s_name = std::format("Sides<{}>", Id);
        return s_name.c_str();
    }

    template <uint32_t, class> friend struct Hooks::HookBase;
    template <class> friend struct Installer;
    template <class T> friend const void* Hooks::EntryOf() noexcept;
};

// T's own name, unqualified (the breadcrumbs' name for a Detour).
template <class T> const char* NameOf() noexcept
{
    static const std::string s_name = []
    {
        std::string_view name = __FUNCSIG__; // "const char *__cdecl Hooks::SidesDetail::NameOf<struct X>(void)"
        name = name.substr(0, name.rfind(">("));
        name = name.substr(name.find_last_of(":< ") + 1);
        return std::string(name);
    }();
    return s_name.c_str();
}

template <class T> struct Installer
{
    using S = Split<T::kId>;

    static void Install(bool aDelayed = true) noexcept
    {
        constexpr auto cHook = &T::Hook; // one Hook per struct, not overloaded
        if constexpr (std::is_base_of_v<OnCopy<T::kId>, T>)
        {
            static_assert(std::is_convertible_v<decltype(cHook), typename S::Copy*>, "Hook: the ID's signature with a CopyRef for its actor");
            if (S::Put(&S::Run, S::Name()))
                S::s_copy = cHook;
        }
        else if constexpr (std::is_base_of_v<OnOwned<T::kId>, T>)
        {
            static_assert(std::is_convertible_v<decltype(cHook), typename S::Owned*>, "Hook: the ID's signature with an OwnedRef for its actor");
            if (S::Put(&S::Run, S::Name()))
                S::s_owned = cHook;
        }
        else if constexpr (std::is_base_of_v<OnNotCopy<T::kId>, T>)
        {
            static_assert(std::is_convertible_v<decltype(cHook), Engine::SignatureOf<T::kId>*>, "Hook: the ID's signature (Code/engine/Functions/)");
            if (S::s_owned || S::s_cause)
                spdlog::error("{}: OnNotCopy beside OnOwned or CopyCause", S::Name());
            else if (S::Put(&S::Run, S::Name()))
                S::s_notCopy = cHook;
        }
        else if constexpr (std::is_base_of_v<CopyCause<T::kId>, T>)
        {
            static_assert(S::kCause != kNone, "a cause needs a second Actor* in the signature");
            static_assert(std::is_convertible_v<decltype(cHook), typename S::Cause*>, "Hook: bool, the actor an OwnedRef and its cause a CopyRef");
            if (S::Put(&S::Run, S::Name()))
                S::s_cause = cHook;
        }
        else if constexpr (std::is_base_of_v<Before<T::kId>, T>)
        {
            static_assert(std::is_convertible_v<decltype(cHook), typename S::Guard*>, "Hook: bool and the ID's plain arguments");
            if (!S::Put(&S::Run, S::Name()))
                return;
            for (auto*& pSlot : S::s_before)
                if (!pSlot)
                {
                    pSlot = cHook;
                    return;
                }
            spdlog::error("{}: a third Before", S::Name());
        }
        else
        {
            static_assert(std::is_base_of_v<Detour<T::kId>, T>, "a hook struct derives from OnCopy, OnOwned, CopyCause, Before or Detour");
            static_assert(std::is_convertible_v<decltype(cHook), Engine::SignatureOf<T::kId>*>, "Hook: the ID's signature (Code/engine/Functions/)");
            S::Put(cHook, NameOf<T>(), aDelayed);
        }
    }

    static void ResolveOnly() noexcept
    {
        static_assert(std::is_base_of_v<Detour<T::kId>, T>, "only a Detour is called with its patch off");
        Resolve<T::kId>(S::s_real);
    }
};
} // namespace SidesDetail

// Installs a hook struct (each file's Hooks::Initializer).
template <class T> void Install() noexcept
{
    SidesDetail::Installer<T>::Install();
}

// The code the engine's call enters: T::Hook for a Detour, the side split for the others (LockOrder::IgnoreFrames).
template <class T> const void* EntryOf() noexcept
{
    if constexpr (std::is_base_of_v<Detour<T::kId>, T>)
        return reinterpret_cast<const void*>(&T::Hook);
    else
        return reinterpret_cast<const void*>(&SidesDetail::Split<T::kId>::Run);
}

// A Detour's Real without its patch: its Hook is called directly while the patch is off (Memory's heap hooks).
template <class T> void ResolveOnly() noexcept
{
    SidesDetail::Installer<T>::ResolveOnly();
}

// A Detour installed at once, not with the delayed hooks (a hook the engine runs before they go in).
template <class T> void InstallImmediate() noexcept
{
    static_assert(std::is_base_of_v<Detour<T::kId>, T>, "only a Detour is installed at once");
    SidesDetail::Installer<T>::Install(false);
}
} // namespace Hooks
