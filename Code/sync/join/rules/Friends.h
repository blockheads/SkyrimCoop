#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <string_view>

namespace Coop
{
// Zero for a missing or ambiguous full display name. Only ASCII letters fold case.
[[nodiscard]] uint64_t FindSteamFriend(const std::map<uint64_t, std::string>& aFriends,
                                       std::string_view aName) noexcept;
struct InviteTarget
{
    uint64_t user{};
    std::string_view problem;
};
[[nodiscard]] InviteTarget ResolveInvite(uint64_t aAccount, std::string_view aName,
                                         const std::map<uint64_t, std::string>* apFriends);
} // namespace Coop
