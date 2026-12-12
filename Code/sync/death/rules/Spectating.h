#pragma once
#include <death/DeathTypes.h>
#include <span>
#include <string>

namespace Coop
{
[[nodiscard]] PlayerId WatchSurvivor(std::span<const Survivor> aChoices, PlayerId aCurrent, PlayerId aFirst,
                                      int aDirection);
[[nodiscard]] std::string RecoveryText(const DeathScreen& aScreen, bool aHost);
[[nodiscard]] constexpr uint32_t RequestedControls(uint32_t aWanted, uint32_t aFlags, bool aEnable)
{
    return aEnable ? aWanted | aFlags : aWanted & ~aFlags;
}

[[nodiscard]] constexpr uint32_t ReleaseControls(uint32_t aBefore, uint32_t aHeld)
{
    return aBefore & ~aHeld;
}
} // namespace Coop
