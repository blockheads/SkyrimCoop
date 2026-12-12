#pragma once
#include <Values/CharacterSheet.h>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

namespace Coop
{
// Finish a local capture after all native observations. Never repair an incoming record.
[[nodiscard]] std::optional<CharacterSheet> CaptureTalents(CharacterSheet aSheet);
// A native restore needs the complete set of base and permanent actor values.
[[nodiscard]] bool CanApplyTalents(const CharacterSheet& aSheet);
[[nodiscard]] std::vector<uint32_t> MissingShouts(std::span<const uint32_t> aParty, std::span<const uint32_t> aBase);

struct TalentChanges
{
    std::vector<uint32_t> removePerks;
    std::map<uint32_t, uint8_t> setPerks;
    std::vector<uint32_t> removeSpells, addSpells;
    std::vector<uint32_t> lockWords, unlockWords;
};

struct KnowledgeChanges
{
    // An empty entry clears both discoveries and uses.
    std::map<uint32_t, IngredientKnowledge> ingredients;
    std::vector<uint32_t> forgetEnchantments, learnEnchantments;
};

[[nodiscard]] TalentChanges DecideTalents(const CharacterSheet& aCurrent, const CharacterSheet& aSelected,
                                          std::span<const uint32_t> aLearnedWords);
[[nodiscard]] KnowledgeChanges DecideKnowledge(const CharacterSheet& aCurrent, const CharacterSheet& aSelected);
} // namespace Coop
