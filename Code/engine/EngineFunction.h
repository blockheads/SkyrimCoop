#pragma once

#include <VersionDb.h>

#include <cstdint>
#include <utility>

// An engine function by its Address Library ID, typed once: ENGINE_SIGNATURE in Code/engine/Functions/ gives each ID its
// signature, and every call (ENGINE_FUNCTION) and hook (a hook struct, Hooks/Detour.h) of that ID takes its type from there
// (docs/re/systems/engine-functions.md). An ID with no signature does not compile.
namespace Engine
{
template <uint32_t Id> struct Signature;

template <uint32_t Id> using SignatureOf = Signature<Id>::Type;

template <uint32_t Id, class TSignature = SignatureOf<Id>> struct Function;

template <uint32_t Id, class TRet, class... TArgs> struct Function<Id, TRet(TArgs...)>
{
    using Type = TRet(TArgs...);
    static constexpr uint32_t kId = Id;

    [[nodiscard]] Type* Get() const noexcept
    {
        static const VersionDbPtr<uint8_t> s_function(Id);
        return reinterpret_cast<Type*>(s_function.Get());
    }

    TRet operator()(TArgs... aArgs) const { return Get()(std::forward<TArgs>(aArgs)...); }
};
} // namespace Engine

// In Code/engine/Functions/ only: ID id's one signature, as the engine has it.
#define ENGINE_SIGNATURE(id, ...)                                                                                                          \
    template <> struct Engine::Signature<id>                                                                                               \
    {                                                                                                                                      \
        using Type = __VA_ARGS__;                                                                                                          \
    }

// A call of ID id under the name name, typed by its signature.
#define ENGINE_FUNCTION(name, id) static constexpr Engine::Function<id> name{}
