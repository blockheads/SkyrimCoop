#pragma once
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace TestHarness
{
[[nodiscard]] std::optional<nlohmann::json> ScriptFixture(std::string_view aCommand, const nlohmann::json& aRequest);
[[nodiscard]] std::vector<std::string> UnclassifiedPlayerCalls();
void StopScriptFixture();
} // namespace TestHarness
