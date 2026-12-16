#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

namespace Coop
{
struct SavePort;
}

namespace TestHarness
{
[[nodiscard]] std::optional<nlohmann::json> BaselineFixture(std::string_view aCommand, const nlohmann::json& aRequest);

// Loaded status.game. Full character and inventory reads are request-only.
void ReadBaseline(nlohmann::json& aGame);

// Use for the local guest's GamePorts::saves at session creation. The port outlives the game.
[[nodiscard]] Coop::SavePort& BaselineGuestSaves();
} // namespace TestHarness
