#pragma once
#include <Values/WorldSave.h>
#include <cstdint>
#include <optional>
#include <string_view>

namespace Coop
{
enum class ProgressBoundary : uint8_t
{
    Playing,
    Checkpoint,
    Save, // Only the host observes a save. Guests have no save notification.
    Exit
};

enum class ProgressResult : uint8_t
{
    Ready,
    Unavailable,
    WriteFailed
};

[[nodiscard]] ProgressBoundary ProgressAt(ProgressBoundary aRequested, bool aHosting, uint64_t aNow,
                                          std::optional<uint64_t> aChecked) noexcept;
[[nodiscard]] bool CanReadProgress(ProgressBoundary aBoundary, uint64_t aNow,
                                   std::optional<uint64_t> aUnavailable) noexcept;
[[nodiscard]] std::string_view ProgressNotice(ProgressResult aResult) noexcept;

enum class ProgressFile : uint8_t
{
    New,
    Saved,
    Retry,
    Failed
};

enum class ProgressWork : uint8_t
{
    Idle,
    ReadHost,
    ReadGuest,
    RetryStore,
    Failed
};

struct ProgressPlan
{
    bool report{};
    bool store{};
};

// A new guest needs a first local copy even if installation reproduced the selected character exactly.
[[nodiscard]] ProgressWork NextProgress(uint64_t aHandled, uint64_t aRevision, bool aHosting, ProgressFile aFile,
                                        ProgressBoundary aBoundary = ProgressBoundary::Playing);
// A guest's last file can include newer personal state than its last reported sheet.
// No plan means a failed read. Do not consume the revision or advance the checkpoint time.
[[nodiscard]] std::optional<ProgressPlan> DecideProgress(const Character& aLast, const CharacterSheet& aReported,
                                                         const Character& aSeen, bool aHosting, ProgressFile aFile,
                                                         ProgressBoundary aBoundary = ProgressBoundary::Playing);
} // namespace Coop
