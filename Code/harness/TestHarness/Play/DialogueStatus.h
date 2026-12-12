#pragma once
#include <cstdint>
#include <nlohmann/json_fwd.hpp>

namespace TestHarness
{
void ObserveDialogue();
[[nodiscard]] nlohmann::json TakeDialogueTrace();
[[nodiscard]] nlohmann::json DialogueStatus(uint64_t aFrame);
[[nodiscard]] nlohmann::json FollowerStatus(uint32_t aForm);
[[nodiscard]] bool ForceGreet(uint32_t aForm);
} // namespace TestHarness
