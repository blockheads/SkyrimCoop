#pragma once
#include <string_view>
#include <time/TimeTypes.h>

namespace Coop
{
inline constexpr uint32_t kPauseFlags = 0x1 | 0x20 | 0x1000000;
[[nodiscard]] uint32_t SessionFlags(std::string_view aName, uint32_t aFlags, bool aPlaying,
                                    bool aSharedRest = false);

enum class RestMessage : uint8_t
{
    Update,
    Hide,
    Key,
    Other
};
enum class RestAnswer : uint8_t
{
    Native,
    Drop,
    Cancel,
    Movie // straight to the menu's movie: Skyrim drops a key that arrives off its main thread
};
// What a party game does with a message for its Sleep/Wait menu.
[[nodiscard]] RestAnswer AnswerRest(RestMessage aMessage, bool aCounting, bool aHeld);
[[nodiscard]] bool CloseWindow(const MenuWatch& aWatch, const MenuTarget& aTarget);
// Skyrim fills the race menu's sliders from an update outside the frame's jobs. A live menu needs one between frames.
[[nodiscard]] bool FillSliders(bool aLive, bool aPending, bool aHeld);
} // namespace Coop
