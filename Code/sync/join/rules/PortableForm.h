#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace Coop::PortableForm
{
// One entry per inline ID, including nullable slots. The adapter checks nonzero IDs against the required type.
using References = std::vector<std::pair<uint32_t, uint8_t>>;

// Player base 7, flags 0x03000E36. On success the offset locates the skills block's unwritten padding.
[[nodiscard]] std::optional<size_t> InspectBase(std::string_view aBytes, References& aForms);
// MagicFavorites contains spells and shouts followed by hotkeys (zero for unbound). No other global has IDs here.
[[nodiscard]] bool InspectGlobal(uint32_t aType, std::string_view aBytes, std::vector<uint32_t>& aFavorites);
} // namespace Coop::PortableForm
