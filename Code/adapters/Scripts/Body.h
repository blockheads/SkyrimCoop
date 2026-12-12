#pragma once
#include <Values/CharacterSheet.h>
#include <optional>

namespace Coop::Native
{
struct PersonalChecks;

// Called alongside the personal GLOB records, outside VM callbacks.
[[nodiscard]] std::optional<VampireState> ReadVampire(const PersonalChecks& aChecks, bool aExpected);
[[nodiscard]] bool RestoreVampire(const PersonalChecks& aChecks, const VampireState& aState);
} // namespace Coop::Native
