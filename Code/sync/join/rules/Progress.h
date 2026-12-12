#pragma once
#include <Values/WorldSave.h>
#include <cstdint>
#include <join/CharacterTypes.h>
#include <optional>
#include <string_view>

namespace Coop
{
enum class ProgressBoundary : uint8_t
{
    Playing,
    Save, // Only the host observes a save. Guests have no save notification.
    Exit
};

enum class ProgressResult : uint8_t
{
    Ready,
    Unavailable,
    WriteFailed
};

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
    Practice,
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

[[nodiscard]] SkillExperience ExperienceOf(const CharacterSheet& aSheet);
[[nodiscard]] SkillUpdates ChangedSkills(const SkillExperience& aBefore, const SkillExperience& aAfter);
[[nodiscard]] bool ValidPractice(const SkillUpdates& aSkills);

[[nodiscard]] bool ScriptCheckDue(bool aHosting, uint64_t aNow, std::optional<uint64_t> aLastCheck) noexcept;
// An empty list means unchanged. A new binding or a different layout needs a complete sheet.
[[nodiscard]] std::optional<ScriptUpdates> ChangedScriptFields(const QuestStates& aReported, const QuestStates& aSeen);
void RetainMissingQuests(QuestStates& aSeen, const QuestStates& aKnown);

// A new guest needs a first local copy even if installation reproduced the selected character exactly.
[[nodiscard]] ProgressWork NextProgress(ProgressStamp aHandled, ProgressStamp aRevision, bool aHosting,
                                        ProgressFile aFile, ProgressBoundary aBoundary = ProgressBoundary::Playing,
                                        uint64_t aNow = 0, std::optional<uint64_t> aLastSkillRead = {},
                                        bool aRenamed = false);
// The last file, full report and later script updates can all differ.
// No plan means a failed read. Do not consume the revision.
[[nodiscard]] std::optional<ProgressPlan> DecideProgress(const Character& aLast, const CharacterSheet& aReported,
                                                         const Character& aSeen, bool aHosting, ProgressFile aFile,
                                                         ProgressBoundary aBoundary = ProgressBoundary::Playing,
                                                         const QuestStates* apSentScripts = nullptr);
} // namespace Coop
