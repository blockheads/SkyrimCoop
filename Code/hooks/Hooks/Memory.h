#pragma once

#include <windows.h>

#include <mem/mem.h>
#include <mem/module.h>

#include <BSCore/LockOrder.h>
#include <NoCopyMove.h>

#include <Hooks/MemoryVP.h>
#ifdef _WIN32
#include <Hooks/SkseBranchPatch.h>
#endif

namespace Hooks
{
    using TNameHandler = void(*)(void*, const char*);

    namespace detail
    {
        // dumbs down a class member ptr to a generic
        // void ptr, this is technically undefined behavior
        // but is verified to always work on MSVC
        // https://stackoverflow.com/questions/8121320/get-memory-address-of-member-function
        template<typename TOut, typename TIn>
        TOut PunType(TIn in)
        {
            union
            {
                TIn  in;
                TOut out;
            }
            u = { in };

            return u.out;
        }

        inline static mem::pointer currentBase;
        inline static TNameHandler nameHandler = nullptr;
    }

    class BaseOverrideContext final
    {
    public:
        explicit BaseOverrideContext(const mem::pointer aNewPtr)
        {
            m_prevBase = detail::currentBase;
            detail::currentBase = aNewPtr;
        }

        ~BaseOverrideContext()
        {
            detail::currentBase = m_prevBase;
        }

        NO_COPY_MOVE(BaseOverrideContext);

    private:
        mem::pointer m_prevBase;
    };

    inline void SetBase(const mem::pointer acBase, const mem::module* apOptModule)
    {
        detail::currentBase = apOptModule ? mem::pointer(static_cast<uintptr_t>(acBase - apOptModule->start)) : acBase - 0x140000000;
    }

    constexpr bool IsVAOnly(const mem::pointer aEa)
    {
        // don't tune fixed addresses, which are bigger than a VA.
        return aEa <= UINT_MAX;
    }

    MEM_STRONG_INLINE void TuneBase(mem::pointer const& arAddress)
    {
        arAddress.add(detail::currentBase.as<size_t>());
    }

    template<typename T>
    MEM_STRONG_INLINE void Put(mem::pointer aEa, const T acVal) noexcept
    {
        if (IsVAOnly(aEa)) TuneBase(aEa);
#ifdef _WIN32 // SKSE-loaded: game code pages are read-only and may be >2GB from us
        if (PatchesSuppressed())
            return;
        RecordPatch(aEa.as<void*>(), sizeof(T));
        const vp::ScopedContext writable(aEa, sizeof(T));
#endif

        if constexpr (std::is_trivially_copyable_v<T> && sizeof(T) < sizeof(uintptr_t))
            // directly set value if it fits within one register
            *reinterpret_cast<T*>(aEa.as<uintptr_t>()) = acVal;
        else
            std::memcpy(aEa.as<void*>(), &acVal, sizeof(T));
    }

    MEM_STRONG_INLINE void Nop(mem::pointer aEa, size_t aLength) noexcept
    {
        if (IsVAOnly(aEa)) TuneBase(aEa);
#ifdef _WIN32
        if (PatchesSuppressed())
            return;
        RecordPatch(aEa.as<void*>(), aLength);
        const vp::ScopedContext writable(aEa, aLength);
#endif
        mem::region(aEa, aLength).fill(0x90);
    }

    // jump function
    template<typename T>
    MEM_STRONG_INLINE constexpr void Jump(mem::pointer aEa, const T& aFunc) noexcept
    {
        if (IsVAOnly(aEa)) TuneBase(aEa);
#ifdef _WIN32
        detail::WriteSkseBranch(aEa.as<void*>(), reinterpret_cast<const void*>(aFunc), 0xE9);
#else
        Put<uint8_t>(aEa, 0xE9);
        Put<int32_t>(aEa.as<intptr_t>() + 1, (intptr_t)aFunc - aEa.as<intptr_t>() - 5);
#endif
    }

    template <typename T>
    MEM_STRONG_INLINE T GetCall(mem::pointer aEa)
    {
        if (IsVAOnly(aEa)) TuneBase(aEa);

        // call length
        uintptr_t target = aEa.as<uintptr_t>() + 5;
        target += static_cast<uintptr_t>(static_cast<intptr_t>(*reinterpret_cast<int32_t*>(aEa.as<uintptr_t>() + 1))); // NOLINT(clang-analyzer-optin.core.FixedAddressDereference): the call site's own code

        return reinterpret_cast<T>(target);
    }

    template <typename TFunc>
    MEM_STRONG_INLINE void PutCall(mem::pointer aEa, const TFunc& new_fn)
    {
        if (IsVAOnly(aEa)) TuneBase(aEa);
#ifdef _WIN32
        detail::WriteSkseBranch(aEa.as<void*>(), reinterpret_cast<const void*>(*new_fn), 0xE8);
#else
        // put new call VA
        int32_t disp = static_cast<int32_t>(reinterpret_cast<uintptr_t>(*new_fn) - aEa.as<uintptr_t>() - 5);

        Put<uint8_t>(aEa, 0xE8);
        Put<int32_t>(aEa.as<uintptr_t>() + 1, disp);
#endif
    }

    template <typename TFunc>
    MEM_STRONG_INLINE void SwapCall(mem::pointer aEa, TFunc& old_fn, const TFunc& new_fn)
    {
        if (IsVAOnly(aEa)) TuneBase(aEa);

        old_fn = GetCall<TFunc>(aEa);
        LockOrder::Forwards(reinterpret_cast<const void*>(new_fn), reinterpret_cast<const void*>(old_fn));
#ifdef _WIN32
        detail::WriteSkseBranch(aEa.as<void*>(), reinterpret_cast<const void*>(*new_fn), 0xE8);
#else
        // put new call VA
        int32_t disp = static_cast<int32_t>(reinterpret_cast<uintptr_t>(*new_fn) - aEa.as<uintptr_t>() - 5);

        Put<uint8_t>(aEa, 0xE8);
        Put<int32_t>(aEa.as<uintptr_t>() + 1, disp);
#endif
    }

    // Support code for reflection - don't use
    MEM_STRONG_INLINE void SetNameHandler(TNameHandler aHandler) { detail::nameHandler = aHandler; }
    MEM_STRONG_INLINE void InvokeNameHandler(const char* apcName) { detail::nameHandler(nullptr, apcName); }
}
