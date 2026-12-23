#pragma once
#include <nlohmann/json_fwd.hpp>
#include <optional>
#include <string_view>

namespace TestHarness
{
[[nodiscard]] nlohmann::json OpenMenus();
// Layout units a pixel of this game's window: the harness clicks in a 1280 wide layout, whatever the window's size.
[[nodiscard]] float LayoutScale();
[[nodiscard]] nlohmann::json Cursor();
[[nodiscard]] std::optional<nlohmann::json> MenuCommand(std::string_view aName, const nlohmann::json& aRequest);
} // namespace TestHarness
