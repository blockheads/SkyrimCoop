#pragma once
#include <Values/ActorPresentation.h>
#include <Values/CharacterSheet.h>
#include <array>
#include <cstdint>
#include <map>
#include <vector>

namespace Coop
{
// Local observations only. No saved base, global blocks, inventory or plugin-wide knowledge scan.
struct ProgressFacts
{
    Appearance looks;
    uint16_t level{};
    uint8_t perkPoints{};
    uint32_t training{};
    float experience{}, souls{};
    std::array<Skill, 18> skills{};
    std::array<float, 4> permanent{};
    std::map<uint32_t, uint8_t> perks;
    std::vector<uint32_t> spells, words;
    std::array<uint32_t, 3> magic{};
    std::array<float, 3> damage{};
    bool firstPerson{};
    std::map<uint16_t, float> effects; // Active effect instance -> elapsed seconds.
    std::map<uint32_t, float> cooldowns;
    uint64_t menus{}, raceMenus{};
    bool operator==(const ProgressFacts&) const = default;
};
} // namespace Coop
