#pragma once

#include <cstdint>

namespace LockRow
{
// Unlocked-at-level refs keep ExtraLock (Cmd_Unlock / LockpickingMenu::Unlock 51968), so a guest
// joining with no ExtraLock still creates one whenever a lock level is carried.
constexpr bool NeedsExtraLock(bool aLocked, uint8_t aLevel) noexcept
{
    return aLocked || aLevel != 0;
}
} // namespace LockRow
