#pragma once
#include <Values/StackKey.h>
#include <array>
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
struct StarterOutfit
{
    bool clear{};
    std::array<uint32_t, 2> garments{};
    int32_t count{};
    [[nodiscard]] bool Matches(const Bag& aBag) const;
};
struct NameEvent
{
    uintptr_t menu{};
    bool nonempty{};
    [[nodiscard]] bool Completes(uintptr_t aExpected) const;
    [[nodiscard]] static bool Named(bool aWatching, uintptr_t aExpected);
};
} // namespace Coop
