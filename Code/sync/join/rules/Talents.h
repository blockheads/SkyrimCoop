#pragma once
#include <cstdint>
#include <join/CharacterTypes.h>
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

[[nodiscard]] TalentChanges DecideTalents(const CharacterSheet& aCurrent, const CharacterSheet& aSelected,
                                          std::span<const uint32_t> aLearnedWords);
[[nodiscard]] KnowledgeChanges DecideKnowledge(const CharacterSheet& aCurrent, const CharacterSheet& aSelected);
} // namespace Coop
