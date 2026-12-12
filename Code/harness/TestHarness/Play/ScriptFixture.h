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
// A queued VM callback can still point into this DLL. Refuse a hot swap until Skyrim releases it.
[[nodiscard]] bool StopScriptFixture();
} // namespace TestHarness
