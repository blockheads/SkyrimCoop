#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

struct TESObjectREFR;

namespace TestHarness
{
[[nodiscard]] std::optional<nlohmann::json> BodyFixture(std::string_view aCommand, const nlohmann::json& aRequest);
// The collision array consumed by world_state and first_body().
[[nodiscard]] nlohmann::json BodyCollisions(TESObjectREFR& aRef);

// On the game thread after the world update, before polling commands. Stop before unloading the harness.
void PollBodyFixture();
void StopBodyFixture();
} // namespace TestHarness
