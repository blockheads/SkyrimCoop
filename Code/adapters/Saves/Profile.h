#pragma once
#include <filesystem>
#include <optional>

namespace Coop::Native
{
// Between frames. An empty path means Skyrim has no usable save location.
[[nodiscard]] std::filesystem::path SaveDirectory();
[[nodiscard]] std::filesystem::path ProfileDirectory();
[[nodiscard]] std::optional<bool> PlayerAlive();
} // namespace Coop::Native
