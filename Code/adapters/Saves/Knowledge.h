#pragma once
#include <join/CharacterTypes.h>

namespace Coop::Native
{
inline constexpr uint32_t kPlayerKnows = 1u << 6; // TESForm::kKnown on enchantments and words
[[nodiscard]] bool ReadKnowledge(CharacterSheet& aSheet);
[[nodiscard]] bool HasKnowledgeForms(const CharacterSheet& aSheet);
[[nodiscard]] bool ApplyKnowledge(const KnowledgeChanges& aChanges);
} // namespace Coop::Native
