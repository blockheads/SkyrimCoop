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

InviteTarget ResolveInvite(uint64_t aAccount, std::string_view aName, const std::map<uint64_t, std::string>* apFriends)
{
    if (!aAccount)
        return {0, "Sign into Steam to invite a friend."};
    if (aName.empty())
        return {};
    if (!apFriends)
        return {0, "Steam couldn't open your friends list."};
    const auto user = FindSteamFriend(*apFriends, aName);
    if (!user)
        return {0, "Use your friend's exact Steam name or open the invite overlay with /steam."};
    return {user, {}};
}
} // namespace Coop
