#pragma once

#include <Structs/ScriptValue.h>

#include <optional>
#include <type_traits>
#include <variant>
#include <utility>

// Script values between this game and the session, with no engine types (ScriptValues.cpp): a form an actor's session
// id, else its GameId (FormIds.h); back, none for a form not in this game (IFormBridge::FormExists).
namespace Utils
{
// The value with its form made a TTo (aToForm: none when it cannot be), the rest as it is.
template <class TTo, class TFrom, class TToForm>
std::optional<ScriptValueOf<TTo>> MapForm(const ScriptValueOf<TFrom>& acValue, TToForm&& aToForm) noexcept
{
    return std::visit(
        [&aToForm]<class T>(const T& acAlternative) -> std::optional<ScriptValueOf<TTo>> {
            if constexpr (std::is_same_v<T, TFrom>)
            {
                if (auto form = std::forward<TToForm>(aToForm)(acAlternative))
                    return ScriptValueOf<TTo>{std::in_place_type<TTo>, *form};
                return std::nullopt;
            }
            else
                return ScriptValueOf<TTo>{std::in_place_type<T>, acAlternative};
        },
        acValue);
}

// A script value of this game as the session carries it (a form: an actor's session id, else its GameId), and back
// (none: its form is not in this game).
ScriptValue ToScriptValue(const LocalValue& acValue) noexcept;
std::optional<LocalValue> ToLocalValue(const ScriptValue& acValue) noexcept;
// A script call the same way, its self and arguments (none: one names a form not in this game).
ScriptCall ToScriptCall(const LocalCall& acCall) noexcept;
std::optional<LocalCall> ToLocalCall(const ScriptCall& acCall) noexcept;
} // namespace Utils
