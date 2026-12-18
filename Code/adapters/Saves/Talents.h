#pragma once
#include <cstdint>
#include <join/CharacterTypes.h>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

struct PlayerCharacter;
struct TESNPC;

namespace Coop::Native
{
[[nodiscard]] std::optional<CharacterSheet> ReadTalents(PlayerCharacter& aPlayer, CharacterSheet aSheet);

// Apply only a complete, checked sheet.
[[nodiscard]] std::optional<ShoutLists> ApplyBase(PlayerCharacter& aPlayer, const CharacterSheet& aSheet);
[[nodiscard]] bool AddShouts(PlayerCharacter& aPlayer, std::span<const uint32_t> aShouts);
// Silence the soul gain sink (38505) around this write.
[[nodiscard]] bool ApplySkills(PlayerCharacter& aPlayer, const CharacterSheet& aSheet);

[[nodiscard]] std::vector<uint32_t> ShoutIds(const TESNPC& aBase);
void ReadPerkRanks(const PlayerCharacter& aPlayer, std::map<uint32_t, uint8_t>& aPerks);
void ReadPerksAndSpells(PlayerCharacter& aPlayer, std::map<uint32_t, uint8_t>& aPerks, std::vector<uint32_t>& aSpells);
// The player base's spell list, which Actor::HasSpell (38782, through 38781) reads after the added spells.
[[nodiscard]] std::vector<uint32_t> BaseSpellIds(const PlayerCharacter& aPlayer);
// Observe perks, added spells and unlocked words after both sets of shouts are on the base.
[[nodiscard]] bool ReadLearned(PlayerCharacter& aPlayer, CharacterSheet& aSheet);
[[nodiscard]] std::string TalentName(uint32_t aForm);
[[nodiscard]] bool ApplyWords(PlayerCharacter& aPlayer, std::span<const uint32_t> aLock,
                              std::span<const uint32_t> aUnlock);
[[nodiscard]] bool ApplyPerks(PlayerCharacter& aPlayer, std::span<const uint32_t> aRemove,
                              const std::map<uint32_t, uint8_t>& aSet);
[[nodiscard]] bool ApplySpells(PlayerCharacter& aPlayer, std::span<const uint32_t> aRemove,
                               std::span<const uint32_t> aAdd);
} // namespace Coop::Native
