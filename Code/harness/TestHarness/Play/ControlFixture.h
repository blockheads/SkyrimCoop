#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

namespace Rml
{
class Context;
}

namespace TestHarness
{
// Dispatch before MenuCommand and the world gate so timed device events can be queued.
[[nodiscard]] std::optional<nlohmann::json> ControlFixture(std::string_view aCommand, const nlohmann::json& aRequest);
void PollControls();
void StopControls();
void ReadControls(nlohmann::json& aPlayer);
[[nodiscard]] bool KillCamera();

// Only the serialized draw may inspect RmlUi, after layout.
void ObserveControlUi(Rml::Context& aContext);
} // namespace TestHarness
