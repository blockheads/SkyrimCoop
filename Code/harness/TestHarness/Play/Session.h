#pragma once
#include <charconv>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

namespace TestHarness
{
[[nodiscard]] inline std::optional<uint16_t> ParsePort(std::string_view aPort)
{
    if (aPort.empty() || aPort.size() > 5)
        return {};
    uint16_t port{};
    const auto* end = std::to_address(aPort.end());
    const auto [last, ec] = std::from_chars(std::to_address(aPort.begin()), end, port);
    if (ec != std::errc{} || last != end || port == 0)
        return {};
    return port;
}

// session.txt contains "<32 hex digits>" to host or "<32 hex digits> join <port>".
inline std::optional<uint16_t> JoinPort(std::string_view aLine)
{
    constexpr size_t kIdSize = 32;
    if (aLine.size() < kIdSize ||
        aLine.substr(0, kIdSize).find_first_not_of("0123456789abcdef") != std::string_view::npos)
        return {};
    aLine.remove_prefix(kIdSize);
    if (aLine.empty())
        return 0;
    constexpr std::string_view prefix = " join ";
    if (!aLine.starts_with(prefix))
        return {};
    aLine.remove_prefix(prefix.size());
    return ParsePort(aLine);
}
} // namespace TestHarness
