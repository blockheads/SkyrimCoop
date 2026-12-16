#pragma once
#include <string_view>
#include <time/TimeTypes.h>

namespace Coop
{
inline constexpr uint32_t kPauseFlags = 0x1 | 0x20 | 0x1000000;
[[nodiscard]] uint32_t SessionFlags(std::string_view aName, uint32_t aFlags, bool aPlaying,
                                    bool aSharedRest = false);
[[nodiscard]] bool CloseWindow(const MenuWatch& aWatch, const MenuTarget& aTarget);
} // namespace Coop
