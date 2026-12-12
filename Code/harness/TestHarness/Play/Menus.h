#pragma once
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string_view>

namespace TestHarness
{
[[nodiscard]] nlohmann::json OpenMenus();
[[nodiscard]] nlohmann::json Cursor();
[[nodiscard]] std::optional<nlohmann::json> MenuCommand(std::string_view aName, const nlohmann::json& aRequest);
} // namespace TestHarness
