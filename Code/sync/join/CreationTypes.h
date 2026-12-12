#pragma once

namespace Coop
{
struct CreationMenus
{
    bool loading{};
    bool mainMenu{};
    bool raceMenu{};
    bool naming{}; // Message box or text entry.
};

// DLC1Init can grant these independently after a start by cell.
struct CreationGrants
{
    bool dawnguard{};
    bool perk{};
    bool ability{};
};
} // namespace Coop
