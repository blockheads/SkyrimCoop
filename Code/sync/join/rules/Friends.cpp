#include <core/rules/Text.h>
#include <join/rules/Friends.h>

namespace Coop
{
uint64_t FindSteamFriend(const std::map<uint64_t, std::string>& aFriends, std::string_view aName) noexcept
{
    if (aName.find_first_not_of(" \t\r\n") == std::string_view::npos)
        return 0;
    uint64_t match{};
    for (const auto& [id, name] : aFriends)
    {
        if (!Named(name, aName))
            continue;
        if (match)
            return 0;
        match = id;
    }
    return match;
}
} // namespace Coop
