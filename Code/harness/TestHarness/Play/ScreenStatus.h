#pragma once
#include <nlohmann/json_fwd.hpp>

namespace TestHarness
{
void LoadedScreen();
[[nodiscard]] nlohmann::json ScreenStatus();
} // namespace TestHarness
