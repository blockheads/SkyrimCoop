#pragma once

#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

namespace TestHarness
{
// Poll on the frame thread even between status writes. Pass false during loads.
void PollActorFixture(bool aLoaded);
[[nodiscard]] nlohmann::json ActorObservations();
[[nodiscard]] std::optional<nlohmann::json> ActorFixture(std::string_view aCommand, const nlohmann::json& aRequest);
} // namespace TestHarness
