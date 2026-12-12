#include <join/rules/Creation.h>

namespace Coop
{
CreationStep DecideCreation(CreationStep aStep, const CreationFacts& aFacts)
{
    using enum CreationStep;
    if (aStep == Complete || aStep == Failed)
        return aStep;
    // A delayed first observation of the open creator already belongs to the player.
    const bool choosing = aStep == Customize || (aStep == OpenMenu && aFacts.raceMenu);
    if (aFacts.refused || (!choosing && aFacts.expired))
        return Failed;
    if (aFacts.loading)
        return aStep;

    if (aStep == Begin || aStep == ReturnToMenu)
    {
        if (!aFacts.available)
            return Failed;
        // CenterOnCell in a running game would move the existing character.
        return aFacts.mainMenu ? EnterRoom : ReturnToMenu;
    }
    if (aFacts.mainMenu)
        return aStep == EnterRoom ? EnterRoom : Failed;

    switch (aStep)
    {
    case EnterRoom:
        return aFacts.inRoom ? Dress : EnterRoom;
    case Dress:
        return aFacts.inRoom && aFacts.dressed ? OpenMenu : Dress;
    case OpenMenu:
        return aFacts.raceMenu ? Customize : OpenMenu;
    case Customize:
        if (aFacts.raceMenu || aFacts.naming)
            return Customize;
        // Give Skyrim a frame after closing the menu to finish changing the player.
        return aFacts.named ? Finalize : Failed;
    case Finalize:
        return aFacts.inRoom && !aFacts.raceMenu && !aFacts.naming ? AddRaceSpells : Finalize;
    case AddRaceSpells:
        return aFacts.inRoom && aFacts.spellsGiven ? Complete : AddRaceSpells;
    default:
        return Failed;
    }
}
} // namespace Coop
