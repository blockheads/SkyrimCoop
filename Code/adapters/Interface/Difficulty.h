#pragma once
#include <cstdint>

struct Setting;

namespace Coop::Native
{
[[nodiscard]] uint32_t DifficultyPreference() noexcept;
[[nodiscard]] uint32_t PlayerDifficulty() noexcept;
void SetDifficultyPreference(uint32_t aChoice) noexcept;
void ApplyDifficulty(uint32_t aChoice) noexcept;
[[nodiscard]] bool CopyDifficultySetting(const Setting& aSetting, Setting& aCopy, uint32_t aChoice) noexcept;
} // namespace Coop::Native
