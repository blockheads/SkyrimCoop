#pragma once
#include <string_view>
#include <time/TimeTypes.h>

namespace Coop
{
inline constexpr uint32_t kPauseFlags = 0x1 | 0x20 | 0x1000000;
[[nodiscard]] bool PersonalMenu(std::string_view aName);
[[nodiscard]] uint32_t SessionFlags(std::string_view aName, uint32_t aFlags, bool aPlaying);
[[nodiscard]] bool CloseWindow(const MenuWatch& aWatch, const MenuTarget& aTarget);
} // namespace Coop
