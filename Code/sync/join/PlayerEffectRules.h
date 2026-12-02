#pragma once

#include <cstdint>

namespace PlayerEffectRules
{
// Summons and aimed/target-location/concentration timed effects must not be saved or recast through
// CastSpellImmediate (34404): a missed FindPickTarget leaves MagicCaster::pCurrentSpell stuck.
constexpr bool ShouldCarryTimedEffect(uint32_t aArchetype, uint32_t aCastType, uint32_t aDeliveryType) noexcept
{
    constexpr uint32_t kSummonCreature = 18;
    constexpr uint32_t kConcentration = 2;
    constexpr uint32_t kAimed = 2;
    constexpr uint32_t kTargetLocation = 4;
    if (aArchetype == kSummonCreature || aCastType == kConcentration)
        return false;
    return aDeliveryType != kAimed && aDeliveryType != kTargetLocation;
}
} // namespace PlayerEffectRules
