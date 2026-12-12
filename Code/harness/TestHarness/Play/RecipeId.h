#pragma once

#include <Values/StackKey.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <vector>

namespace TestHarness::Items
{
// Preserve the old diagnostic id across load orders with matching plugin indices.
// Only the full native mixture is used by gameplay.
[[nodiscard]] inline uint32_t RecipeId(const Coop::Mixture& aMixture)
{
    std::vector<std::array<uint32_t, 5>> keys;
    for (const auto& effect : aMixture.effects)
    {
        const auto form = static_cast<uint32_t>(effect.effect);
        keys.push_back({form >> 24, form & 0xffffff, std::bit_cast<uint32_t>(effect.magnitude),
                        static_cast<uint32_t>(effect.area), static_cast<uint32_t>(effect.duration)});
    }
    std::ranges::sort(keys);
    uint32_t hash = 2166136261u;
    const auto mix = [&](uint32_t aWord) {
        for (unsigned shift = 0; shift < 32; shift += 8)
            hash = (hash ^ ((aWord >> shift) & 0xff)) * 16777619u;
    };
    mix(aMixture.poison);
    for (const auto& key : keys)
        for (const auto word : key)
            mix(word);
    return hash;
}
} // namespace TestHarness::Items
