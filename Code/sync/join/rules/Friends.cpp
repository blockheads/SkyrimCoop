#include <algorithm>
#include <join/rules/Friends.h>

namespace Coop
{
uint64_t FindSteamFriend(const std::map<uint64_t, std::string>& aFriends, std::string_view aName) noexcept
{
    if (aName.find_first_not_of(" \t\r\n") == std::string_view::npos)
        return 0;
    const auto fold = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
    uint64_t match{};
    for (const auto& [id, name] : aFriends)
    {
        if (!std::ranges::equal(name, aName, {}, fold, fold))
            continue;
        if (match)
            return 0;
        match = id;
    }
    return match;
}
} // namespace Coop
