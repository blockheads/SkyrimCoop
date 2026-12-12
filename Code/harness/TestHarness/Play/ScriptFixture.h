#pragma once
#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

namespace TestHarness
{
[[nodiscard]] std::optional<nlohmann::json> ScriptFixture(std::string_view aCommand, const nlohmann::json& aRequest);
// A queued VM callback can still point into this DLL. Refuse a hot swap until Skyrim releases it.
[[nodiscard]] bool StopScriptFixture();
} // namespace TestHarness
