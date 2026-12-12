#pragma once
#include <Values/CharacterSheet.h>
#include <optional>

namespace Coop::Native
{
// Called alongside the personal GLOB records, outside VM callbacks.
[[nodiscard]] std::optional<VampireState> ReadVampire(bool aExpected);
[[nodiscard]] bool RestoreVampire(const VampireState& aState);
} // namespace Coop::Native
