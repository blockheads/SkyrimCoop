#pragma once
#include <Values/CharacterSheet.h>
#include <cstdint>
#include <optional>

namespace Coop
{
enum class ProgressBoundary : uint8_t
{
    Playing,
    Save,
    Exit
};

enum class ProgressStep : uint8_t
{
    Retry,
    Unchanged,
    Report // Write locally and report this same sheet.
};

// Sample before ReadCharacter. Acknowledge only that revision on Unchanged or after both writes succeed.
// Only a successful report replaces the last sheet. Keep a failed read or delivery and its boundary pending.
[[nodiscard]] bool ProgressDue(uint64_t aHandled, uint64_t aRevision,
                               ProgressBoundary aBoundary = ProgressBoundary::Playing);
[[nodiscard]] ProgressStep DecideProgress(const CharacterSheet* apReported, const std::optional<CharacterSheet>& aRead,
                                          ProgressBoundary aBoundary = ProgressBoundary::Playing);
} // namespace Coop
