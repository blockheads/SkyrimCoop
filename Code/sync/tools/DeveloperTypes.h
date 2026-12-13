#pragma once
#include <array>
#include <cstdint>
#include <string_view>

namespace Coop
{
namespace Dev
{
struct NamedForm
{
    std::string_view name;
    uint32_t form;
};

// Skyrim.esm leveled lists. PlaceAtMe rolls the actual NPC at the player's level.
inline constexpr std::array<NamedForm, 6> kSpawnLists{{
    {"wolf", 0xB83C2}, {"bandit", 0x3DECD}, {"draugr", 0x55955},
    {"sabrecat", 0xFE2D5}, {"giant", 0x30529}, {"dragon", 0x5EACF},
}};
} // namespace Dev

struct HorseOrder
{
    uint32_t base{}, faction{}, owner{}, count{};
    int8_t rank{1};
    float firstOffset{200.f}, spacing{150.f};
    bool operator==(const HorseOrder&) const = default;
};
} // namespace Coop
