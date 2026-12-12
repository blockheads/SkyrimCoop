#pragma once
#include <cstdint>
#include <map>
#include <vector>

namespace Coop
{
struct CreationMenus
{
    bool loading{};
    bool mainMenu{};
    bool raceMenu{};
    bool naming{}; // Message box or text entry.
};

// Scripted perks and abilities can change without a progress event.
struct StartupProgress
{
    uint64_t revision{};
    std::map<uint32_t, uint8_t> perks;
    std::vector<uint32_t> spells;
    bool operator==(const StartupProgress&) const = default;
};
} // namespace Coop
