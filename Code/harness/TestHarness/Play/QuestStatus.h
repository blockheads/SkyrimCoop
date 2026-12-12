#pragma once
#include <nlohmann/json_fwd.hpp>

namespace TestHarness
{
[[nodiscard]] nlohmann::json QuestStatus(const nlohmann::json& aRequest);
void StopQuestStatus();
} // namespace TestHarness
