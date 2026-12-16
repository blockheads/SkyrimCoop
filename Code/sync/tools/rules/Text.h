#pragma once
#include <algorithm>
#include <string_view>

namespace Coop
{
[[nodiscard]] inline bool SameChatWord(std::string_view aLeft, std::string_view aRight) noexcept
{
    const auto fold = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    return std::ranges::equal(aLeft, aRight, {}, fold, fold);
}
} // namespace Coop
