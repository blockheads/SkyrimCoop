#pragma once
#include <Values/StackKey.h>
#include <span>
#include <string_view>

namespace Coop
{
inline constexpr std::string_view kPartyMark = "[Q] ";

// Facts from one live alias. The instance pointer and the created reference's FF number are game-local.
struct AliasFact
{
    uint32_t quest{};
    uint32_t slot{};
    uint16_t fill{};
    uint32_t event{};
    bool questObject{};
};

enum class Grant : uint8_t
{
    Personal,
    MissingKey,
    StoryGift,
    Shared,
    ReturnedDrop
};
enum class GrantOperation : uint8_t
{
    Pickup,
    Transfer,
    Add,
    Equip
};
enum class GrantSource : uint8_t
{
    World,
    Holder
};
enum class GrantTarget : uint8_t
{
    Player,
    Other
};
enum class GrantCause : uint8_t
{
    Personal,
    Story
};
struct GrantFacts
{
    StackKey item;
    bool key{};
    std::span<const AliasFact> aliases{};
    GrantOperation operation{};
    GrantSource source{};
    GrantTarget target{};
    GrantCause cause{};
};
} // namespace Coop
