#pragma once

#include <charconv>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string_view>
#include <system_error>

namespace Coop
{
// SKSE can omit the process arguments. Steam Apps may still have the launch invite.
[[nodiscard]] inline uint64_t ParseConnectLobby(std::string_view aProcess, std::string_view aApps = {}) noexcept
{
    constexpr std::string_view flag = "+connect_lobby";
    constexpr std::string_view separators = " \t\"";
    for (auto line : {aProcess, aApps})
    {
        const auto at = line.find(flag);
        if (at == std::string_view::npos || (at && !separators.contains(line[at - 1])))
            continue;
        line.remove_prefix(at + flag.size());
        const auto first = line.find_first_not_of(separators);
        if (first == 0 || first == std::string_view::npos)
            continue;
        line.remove_prefix(first);
        const auto token = line.substr(0, line.find_first_of(separators));
        uint64_t lobby{};
        const char* pBegin = std::to_address(token.begin());
        const char* pEnd = std::to_address(token.end());
        const auto result = std::from_chars(pBegin, pEnd, lobby);
        if (result.ec == std::errc{} && result.ptr == pEnd && lobby)
            return lobby;
    }
    return 0;
}
} // namespace Coop
