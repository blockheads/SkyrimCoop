#include <join/rules/Creation.h>

namespace Coop
{
namespace
{
// A request can be pending before the first visible fade, loading frame or menu.
bool Pending(CreationStep aStep, const CreationFacts& aFacts) noexcept
{
    using enum CreationStep;
    switch (aStep)
    {
    case ReturnToMenu:
        return !aFacts.menus.mainMenu;
    case EnterRoom:
        return !aFacts.inRoom;
    case Dress:
        return !aFacts.dressed;
    case OpenMenu:
        return !aFacts.menus.raceMenu;
    case AddRaceSpells:
        return !aFacts.spellsGiven;
    default:
        return false;
    }
}
} // namespace

CreationStep DecideCreation(CreationStep aStep, const CreationFacts& aFacts) noexcept
{
    using enum CreationStep;
    const auto& menus = aFacts.menus;
    if (aStep == Complete || aStep == Failed || menus.loading)
        return aStep;

    // A delayed first observation of the open creator already belongs to the player.
    const bool choosing = aStep == Customize || (aStep == OpenMenu && menus.raceMenu);
    if (aStep == Closing || aFacts.cancelled || (aFacts.expired && !choosing))
    {
        if (!aFacts.expired && Pending(aStep, aFacts))
            return aStep;
        return menus.raceMenu || menus.naming ? Closing : Failed;
    }

    if (menus.raceMenu || menus.naming)
        return aStep == OpenMenu && menus.raceMenu ? Customize : aStep;
    if (aStep == Begin || aStep == ReturnToMenu)
    {
        if (!aFacts.available)
            return Failed;
        // CenterOnCell in a running game would move the existing character.
        return menus.mainMenu ? EnterRoom : ReturnToMenu;
    }
    if (menus.mainMenu)
        return aStep == EnterRoom ? EnterRoom : Failed;

    switch (aStep)
    {
    case EnterRoom:
        return aFacts.inRoom ? Dress : EnterRoom;
    case Dress:
        return aFacts.inRoom && aFacts.dressed ? OpenMenu : Dress;
    case OpenMenu:
        return OpenMenu;
    case Customize:
        // Give Skyrim a frame after closing the menu to finish changing the player.
        return aFacts.named ? Finalize : Failed;
    case Finalize:
        return aFacts.inRoom ? AddRaceSpells : Finalize;
    case AddRaceSpells:
        if (!aFacts.inRoom || !aFacts.spellsGiven)
            return AddRaceSpells;
        if (aFacts.grants.dawnguard && (!aFacts.grants.perk || !aFacts.grants.ability))
            return AddRaceSpells;
        return Complete;
    default:
        return Failed;
    }
}
} // namespace Coop
