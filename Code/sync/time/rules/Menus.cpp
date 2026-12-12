#include <algorithm>
#include <time/rules/Menus.h>

namespace Coop
{
bool PersonalMenu(std::string_view aName)
{
    constexpr std::string_view names[]{
        "TweenMenu",     "MagicMenu",     "StatsMenu",      "InventoryMenu", "MessageBoxMenu",
        "ContainerMenu", "FavoritesMenu", "Tutorial Menu",  "Console",       "MapMenu",
        "Journal Menu",  "Crafting Menu", "Lockpicking Menu", "BarterMenu",  "Book Menu",
        "Training Menu", "GiftMenu",      "Sleep/Wait Menu"};
    return std::ranges::any_of(names, [aName](std::string_view aMenu) {
        return std::ranges::equal(aName, aMenu, [](char aLeft, char aRight) {
            const auto lower = [](char aLetter) {
                return aLetter >= 'A' && aLetter <= 'Z' ? aLetter - 'A' + 'a' : static_cast<int>(aLetter);
            };
            return lower(aLeft) == lower(aRight);
        });
    });
}

uint32_t SessionFlags(std::string_view aName, uint32_t aFlags, bool aPlaying)
{
    return aPlaying && PersonalMenu(aName) ? aFlags & ~kPauseFlags : aFlags;
}

bool CloseWindow(const MenuWatch& aWatch, const MenuTarget& aTarget)
{
    if (aTarget.gone || aTarget.handle != aWatch.opened.handle || (aTarget.dead && !aWatch.opened.dead))
        return true;
    // Distant scripted openings stay usable until the player or target moves farther away.
    return aTarget.distance > 400 && (aWatch.opened.distance <= 400 || aTarget.distance > aWatch.closest + 100);
}
} // namespace Coop
