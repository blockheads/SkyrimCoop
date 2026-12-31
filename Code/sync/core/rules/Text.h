#pragma once
#include <algorithm>
#include <string_view>

namespace Coop
{
// ASCII only, whatever the two games' locales are.
[[nodiscard]] constexpr char Lower(char aLetter) noexcept
{
    return aLetter >= 'A' && aLetter <= 'Z' ? static_cast<char>(aLetter - 'A' + 'a') : aLetter;
}

// Skyrim would end the text at a zero byte.
[[nodiscard]] constexpr bool ValidText(std::string_view aText, size_t aMost = std::string_view::npos) noexcept
{
    return aText.size() <= aMost && !aText.contains('\0');
}

// Skyrim keeps the first spelling it meets of any name.
[[nodiscard]] constexpr bool Named(std::string_view aName, std::string_view aExpected) noexcept
{
    return std::ranges::equal(aName, aExpected, {}, Lower, Lower);
}
} // namespace Coop
