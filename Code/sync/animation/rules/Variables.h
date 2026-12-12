#pragma once
#include <Values/GraphPlayback.h>
#include <span>

namespace Coop
{
// Compare the exact inputs the owner supplied. A copy's local graph may have written other values.
[[nodiscard]] std::optional<std::vector<WordChange>> ChangedWords(std::span<const uint32_t> aLast,
                                                                  std::span<const uint32_t> aCurrent);
[[nodiscard]] bool ValidChanges(const GraphInput& aInput);
[[nodiscard]] std::optional<std::vector<uint32_t>> ApplyChanges(std::span<const uint32_t> aLast,
                                                                std::span<const WordChange> aChanges);
} // namespace Coop
