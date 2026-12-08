#pragma once

#include <cstdint>
#include <utility>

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

// CastSpellImmediate (34404) skips FinishCast (34435) on FindTargets (34410) miss, leaving pCurrentSpell set.
template <class TCast, class TIsStuck, class TFinish>
void CastAndFinishIfStuck(TCast&& aCast, TIsStuck&& aIsStuck, TFinish&& aFinish) noexcept
{
    std::forward<TCast>(aCast)();
    if (std::forward<TIsStuck>(aIsStuck)())
        std::forward<TFinish>(aFinish)();
}
} // namespace PlayerEffectRules
