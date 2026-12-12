#pragma once

#include <cstdint>
#include <nlohmann/json.hpp>

struct Actor;

namespace TestHarness
{
[[nodiscard]] nlohmann::json CameraProbe(const nlohmann::json& aRequest);
[[nodiscard]] nlohmann::json CombatTargets(Actor& aActor);
[[nodiscard]] nlohmann::json Sight(Actor& aActor, uint32_t aTarget);
[[nodiscard]] nlohmann::json ProbePath(uint32_t aFrom, uint32_t aTarget);
} // namespace TestHarness
