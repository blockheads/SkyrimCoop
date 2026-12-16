#pragma once
#include <atomic>
#include <cstdint>
#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

struct EventDispatcherManager;

namespace TestHarness
{
[[nodiscard]] std::optional<nlohmann::json> StoryProbes(std::string_view aCommand, const nlohmann::json& aRequest);
void StopStoryProbes();

// quest_status shares the quest hooks with the probes but has its own observation window.
void ArmQuestStatus(EventDispatcherManager& aEvents);
void ReadQuestTrace(nlohmann::json& aStatus, uint32_t aQuest);
} // namespace TestHarness
