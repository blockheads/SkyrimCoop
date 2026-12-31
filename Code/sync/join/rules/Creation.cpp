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

bool TimedOut(CreationStep aStep, const CreationFacts& aFacts) noexcept
{
    using enum CreationStep;
    switch (aStep)
    {
    case Customize:
    case Settle:
        return false;
    // A load can block the frame loop until the requested menu or room is already there.
    case ReturnToMenu:
    case EnterRoom:
    case OpenMenu:
        return aFacts.expired && Pending(aStep, aFacts);
    default:
        return aFacts.expired;
    }
}

// In the game with no menu open.
CreationStep Next(CreationStep aStep, const CreationFacts& aFacts) noexcept
{
    using enum CreationStep;
    const bool done = aFacts.inRoom && !Pending(aStep, aFacts);
    switch (aStep)
    {
    case EnterRoom:
        return done ? Dress : EnterRoom;
    case Dress:
        return done ? OpenMenu : Dress;
    case OpenMenu:
        return OpenMenu;
    case Customize:
        // Give Skyrim a frame after closing the menu to finish changing the player.
        return aFacts.named ? Finalize : Failed;
    case Finalize:
        return done ? AddRaceSpells : Finalize;
    case AddRaceSpells:
        return done ? Settle : AddRaceSpells;
    case Settle:
        if (!aFacts.inRoom)
            return aFacts.expired ? Failed : Settle;
        return aFacts.quietMs >= kQuietMs || aFacts.settlingMs >= kMaxSettleMs ? Complete : Settle;
    default:
        return Failed;
    }
}
} // namespace

CreationStep DecideCreation(CreationStep aStep, const CreationFacts& aFacts) noexcept
{
    using enum CreationStep;
    const auto& menus = aFacts.menus;
    const bool choosing = menus.raceMenu || menus.naming;
    if (aStep == Complete || aStep == Failed || menus.loading)
        return aStep;
    if (aStep == Closing || aFacts.cancelled || TimedOut(aStep, aFacts))
    {
        if (!aFacts.expired && Pending(aStep, aFacts))
            return aStep;
        return choosing ? Closing : Failed;
    }
    if (choosing)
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
    return Next(aStep, aFacts);
}
} // namespace Coop
