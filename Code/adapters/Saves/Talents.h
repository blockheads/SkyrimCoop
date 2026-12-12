#pragma once
#include <Values/CharacterSheet.h>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

struct PlayerCharacter;

namespace Coop::Native
{
// Pass the other observations and CaptureTalents. Only a complete, portable sheet leaves this call.
using FinishTalents = std::optional<CharacterSheet> (*)(CharacterSheet);
[[nodiscard]] std::optional<CharacterSheet> ReadTalents(PlayerCharacter& aPlayer, CharacterSheet aSheet,
                                                        FinishTalents aFinish);

struct ShoutLists
{
    std::vector<uint32_t> party, character, learnedWords;
};

// Run between frames. Pass CanApplyTalents and install the shared FormState checks before loading.
[[nodiscard]] std::optional<ShoutLists> ApplyBase(PlayerCharacter& aPlayer, const CharacterSheet& aSheet,
                                                  bool (*aCheck)(const CharacterSheet&));
[[nodiscard]] bool AddShouts(PlayerCharacter& aPlayer, std::span<const uint32_t> aShouts);
// Silence the soul gain sink (38505) around this write.
[[nodiscard]] bool ApplySkills(PlayerCharacter& aPlayer, const CharacterSheet& aSheet);

// Observe perks, added spells and unlocked words after both sets of shouts are on the base.
[[nodiscard]] bool ReadLearned(PlayerCharacter& aPlayer, CharacterSheet& aSheet);
[[nodiscard]] bool ApplyWords(PlayerCharacter& aPlayer, std::span<const uint32_t> aLock,
                              std::span<const uint32_t> aUnlock);
[[nodiscard]] bool ApplyPerks(PlayerCharacter& aPlayer, std::span<const uint32_t> aRemove,
                              const std::map<uint32_t, uint8_t>& aSet);
[[nodiscard]] bool ApplySpells(PlayerCharacter& aPlayer, std::span<const uint32_t> aRemove,
                               std::span<const uint32_t> aAdd);
} // namespace Coop::Native
