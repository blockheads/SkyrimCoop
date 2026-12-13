#pragma once
#include <cstdint>

namespace Coop
{
struct HorseOrder
{
    uint32_t base{}, faction{}, owner{}, count{};
    int8_t rank{1};
    float firstOffset{200.f}, spacing{150.f};
    bool operator==(const HorseOrder&) const = default;
};
} // namespace Coop
