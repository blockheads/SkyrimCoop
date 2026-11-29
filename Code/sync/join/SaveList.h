#pragma once

#include <cstdint>

// Which saves the Journal's Load lists (docs/re/systems/save-game.md, "Only this playthrough's saves"). No engine.
namespace SaveList
{
enum class Limit : uint8_t
{
    kAll,       // the main menu: every playthrough, as vanilla
    kCurrent,   // in a game: the loaded playthrough's character only
    kNothing,   // a guest in a session: it loads nothing itself
};

[[nodiscard]] constexpr Limit For(bool aAtMainMenu, bool aGuestInSession) noexcept
{
    if (aGuestInSession)
        return Limit::kNothing;
    return aAtMainMenu ? Limit::kAll : Limit::kCurrent;
}

// BuildSaveList's filter (35743) in a game: {id, bit 0 kept | 2 by id | 4 modded}. Id 0's flag is the game's (441528):
// a coc boot keeps a stale one (save-game.md, A game without a character).
struct Filter
{
    uint32_t Id;
    uint32_t Flags;
};
[[nodiscard]] constexpr Filter CurrentFilter(uint32_t aCurrent, bool aPairModded, bool aGameModded, uint32_t aRequestedFlags) noexcept
{
    const bool cModded = aCurrent ? aPairModded : aGameModded;
    return {aCurrent, (aRequestedFlags & 1u) | 2u | (cModded ? 4u : 0u)};
}

// Whether a save or a character row of aCharacter is listed (kAllCharacters: the "Show all saves" row).
inline constexpr uint32_t kAllCharacters = 0xFFFFFFFF;
[[nodiscard]] constexpr bool Shows(Limit aLimit, uint32_t aCurrent, uint32_t aCharacter) noexcept
{
    switch (aLimit)
    {
    case Limit::kAll: return true;
    case Limit::kCurrent: return aCharacter == aCurrent;
    case Limit::kNothing: return false;
    }
    return false;
}
} // namespace SaveList
