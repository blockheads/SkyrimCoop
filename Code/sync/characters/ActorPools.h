#pragma once

#include <array>
#include <cstdint>

namespace ActorPools
{
// The pools: health, magicka and stamina (ActorValueInfo kHealth..kStamina).
constexpr uint32_t kHealth = 24;
constexpr uint32_t kMagicka = 25;
constexpr uint32_t kStamina = 26;
constexpr std::array<uint32_t, 3> kAll{kHealth, kMagicka, kStamina};

constexpr bool IsPool(uint32_t aIndex) noexcept
{
    return aIndex >= kHealth && aIndex <= kStamina;
}

// ActorValueOwner::ForceMode.
enum Mode : uint8_t
{
    kPermanent = 0,
    kTemporary = 1,
    kDamage = 2,
};

// A copy's pools made its owner's: the maximum, the temporary modifier (an enchantment's fortify) as a delta, then
// the current value.
template <class Values, class ReadCurrent, class ReadTemporary, class Force>
void Restore(const Values& acValues, const ReadCurrent& acCurrent, const ReadTemporary& acTemporary, const Force& acForce) noexcept
{
    for (const uint32_t cIndex : kAll)
    {
        if (const auto max = acValues.ActorMaxValuesList.find(cIndex); max != acValues.ActorMaxValuesList.end())
            acForce(kPermanent, cIndex, max->second);
        if (const auto temp = acValues.ActorTemporaryValuesList.find(cIndex); temp != acValues.ActorTemporaryValuesList.end())
        {
            const float cDelta = temp->second - acTemporary(cIndex);
            if (cDelta != 0.f)
                acForce(kTemporary, cIndex, acCurrent(cIndex) + cDelta);
        }
        if (const auto value = acValues.ActorValuesList.find(cIndex); value != acValues.ActorValuesList.end())
            acForce(kDamage, cIndex, value->second);
    }
}
} // namespace ActorPools
