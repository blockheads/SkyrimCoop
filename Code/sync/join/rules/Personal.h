#pragma once
#include <Values/CharacterSheet.h>
#include <array>
#include <map>
#include <optional>
#include <vector>

namespace Coop::Personal
{
// Drop observations that cannot travel. A malformed record received from another game instead fails Valid.
[[nodiscard]] std::optional<PersonalState> Capture(PersonalState aSeen);
[[nodiscard]] bool Valid(const PersonalState& aState);
[[nodiscard]] bool Running(float aElapsed, float aDuration, bool aDispelled);
[[nodiscard]] bool CanCarry(uint32_t aArchetype, uint32_t aCastType, uint32_t aDelivery);
[[nodiscard]] bool FinishCast(uint32_t aCast, uint32_t aCurrent);
[[nodiscard]] PersonalState Advance(PersonalState aState, float aPlayedSeconds);

// Slots 0 and 1 are the held spells, 2 is the selected shout or power. Zero clears the slot.
struct Selection
{
    uint32_t slot{}, form{};
    bool operator==(const Selection&) const = default;
};

struct Restore
{
    std::vector<Selection> selections;
    std::vector<Favorite> favorites;
    std::vector<uint32_t> casts;
    std::map<uint32_t, std::map<uint8_t, float>> elapsed; // spell -> effect index -> seconds
};

// After equipment. Clear inherited magic before equipping, replace favorites and globals, then replace timed effects.
[[nodiscard]] std::optional<Restore> Plan(const PersonalState& aState, const Bag& aBag,
                                          const std::array<uint32_t, 3>& aHeld);

// Only for a timed effect of a spell just recast. A missing index means that effect had already ended.
[[nodiscard]] std::optional<float> Resume(const std::map<uint8_t, float>& aElapsed, uint8_t aIndex, float aDuration);

struct Adjustments
{
    std::array<float, 3> damage{};
    std::optional<bool> firstPerson;
};

// Read damage again after the recasts. Fortifications may have changed the maximum.
[[nodiscard]] std::optional<Adjustments> AfterEffects(const PersonalState& aState, const std::array<float, 3>& aDamage,
                                                      bool aFirstPerson);
} // namespace Coop::Personal
