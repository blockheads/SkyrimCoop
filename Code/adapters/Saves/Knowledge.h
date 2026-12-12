#pragma once
#include <Values/CharacterSheet.h>
#include <cstdint>
#include <map>
#include <span>

namespace Coop::Native
{
inline constexpr uint32_t kPlayerKnows = 1u << 6; // TESForm::kKnown on enchantments and words
[[nodiscard]] bool ReadKnowledge(CharacterSheet& aSheet);
[[nodiscard]] bool HasKnowledgeForms(const CharacterSheet& aSheet);
[[nodiscard]] bool ApplyKnowledge(const std::map<uint32_t, IngredientKnowledge>& aIngredients,
                                  std::span<const uint32_t> aForget, std::span<const uint32_t> aLearn);
} // namespace Coop::Native
