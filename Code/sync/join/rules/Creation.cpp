#include <join/rules/Creation.h>

namespace Coop
{
namespace
{
// Allow late startup changes without waiting indefinitely for scripts that keep changing the player.
// A quiet revision is a capture policy. It cannot prove every quest or mod has finished.
constexpr uint64_t kQuietMs = 5000;
constexpr uint64_t kMaxSettleMs = 15000;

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

    // A load can block the frame loop until the requested menu or room is already there.
    const bool arrived = (aStep == ReturnToMenu && menus.mainMenu) || (aStep == EnterRoom && aFacts.inRoom);
    const bool choosing = aStep == Customize || (aStep == OpenMenu && menus.raceMenu);
    const bool timedOut = aFacts.expired && !arrived && !choosing && aStep != Settle;
    if (aStep == Closing || aFacts.cancelled || timedOut)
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
        return aFacts.inRoom && aFacts.spellsGiven ? Settle : AddRaceSpells;
    case Settle:
        if (!aFacts.inRoom)
            return aFacts.expired ? Failed : Settle;
        return aFacts.quietMs >= kQuietMs || aFacts.settlingMs >= kMaxSettleMs ? Complete : Settle;
    default:
        return Failed;
    }
}
} // namespace Coop
