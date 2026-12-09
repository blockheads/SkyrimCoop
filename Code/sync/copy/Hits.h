#pragma once

#include <cstdint>

// Hits on a copy (Code/hooks/Copy/Hits.cpp, FakeEngine::TakesDamage).
namespace CopyHits
{
// A hit on a copy in its kill move by the partner recorded as its killer (Actor::killerHandle) is the kill move's
// blow: the attacker's game decides the death, so the hit is not forwarded to its owner.
[[nodiscard]] constexpr bool IsKillMoveBlow(bool aCopyInKillMove, uint32_t aCopyKillerFormId, uint32_t aHitterFormId) noexcept
{
    return aCopyInKillMove && aHitterFormId != 0 && aCopyKillerFormId == aHitterFormId;
}
} // namespace CopyHits
