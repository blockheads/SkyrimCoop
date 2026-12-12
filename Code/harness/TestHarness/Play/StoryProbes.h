#pragma once
#include <atomic>
#include <cstdint>
#include <nlohmann/json.hpp>
#include <optional>
#include <string_view>

struct EventDispatcherManager;
struct TESForm;

namespace TestHarness
{
[[nodiscard]] std::optional<nlohmann::json> StoryProbes(std::string_view aCommand, const nlohmann::json& aRequest);
void StopStoryProbes();

// Connect only module-lifetime slots. The probe publishes callbacks while it is armed.
// The two reference intercepts supply their own forced bit and native result.
using ChangeObserver = void (*)(const TESForm*, uint32_t aFlags, bool aForced, bool aRecorded);
void ConnectChangeLog(std::atomic<ChangeObserver>& aSlot);

// Optional. Only the story manager's node log can supply these decisions.
using StoryObserver = void (*)(uint32_t aEvent, int32_t aCode, uint32_t aForm);
void ConnectStoryLog(std::atomic<StoryObserver>& aSlot);

// quest_status shares the quest hooks with the probes but has its own observation window.
void ArmQuestStatus(EventDispatcherManager& aEvents);
void ReadQuestTrace(nlohmann::json& aStatus, uint32_t aQuest);
} // namespace TestHarness
