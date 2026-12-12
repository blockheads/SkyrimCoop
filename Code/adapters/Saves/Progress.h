#pragma once
#include <cstdint>

namespace Coop::Native
{
// Register once when the UI is ready. Stop on the same thread before unloading.
[[nodiscard]] bool WatchProgress();
void StopWatchingProgress();

// Wire ActorBaseChanged to the actor base intercept. Other confirmed personal changes can signal directly.
void ActorBaseChanged(uint32_t aForm, uint32_t aFlags, bool aRecorded) noexcept;
void SetBagClosed(void (*aClosed)()) noexcept;
void SignalProgress() noexcept;
void SkillUsed(int32_t aSkill, float aExperience) noexcept;
[[nodiscard]] uint64_t SkillUses() noexcept;

// Sample after installation and before a capture. Sampling never touches the player.
[[nodiscard]] uint64_t ProgressRevision() noexcept;
} // namespace Coop::Native
