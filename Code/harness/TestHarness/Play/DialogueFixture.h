#pragma once
#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

namespace TestHarness
{
[[nodiscard]] std::optional<nlohmann::json> DialogueFixture(std::string_view aCommand, const nlohmann::json& aRequest);
} // namespace TestHarness
