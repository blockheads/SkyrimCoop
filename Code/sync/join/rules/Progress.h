#pragma once
#include <Values/WorldSave.h>
#include <cstdint>
#include <join/CharacterTypes.h>
#include <optional>
#include <string_view>
#include <utility>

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
    Fields,
    Practice,
    ReadHost,
    ReadGuest,
    RetryStore,
    Failed
};

enum class RepairStep : uint8_t
{
    None,
    Cancel,
    Read,
    FinalRead
};

// A final attempt still reads the sheet, even if it later proves unavailable.
[[nodiscard]] RepairStep PlanRepair(std::optional<ActorLife> aRequest, bool aPendingReward,
                                    std::optional<ActorLife> aCurrent, unsigned aAttempts) noexcept;
[[nodiscard]] bool FreshName(uint64_t aRead, uint64_t aPrevious, std::string_view aName,
                             std::string_view aStored) noexcept;
[[nodiscard]] std::pair<ProgressFile, ProgressResult> StoredProgress(bool aWritten, ProgressWork aWork) noexcept;

struct ProgressTrigger
{
    bool renamed{}, fields{}, reward{}, repair{}, unavailable{};
    bool accepting{true};
};

// A full read can reverse an intervening field or skill report.
struct ProgressReports
{
    const QuestStates* scripts{};
    const SkillExperience* practice{};
    bool requested{};
    bool revisionChanged{};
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

struct ScriptViews
{
    const QuestStates& file;
    const QuestStates& sheet;
    bool pending{}; // Rows queued for the next update.
    bool repair{};  // The host refused an earlier report.
};

struct ScriptHistory
{
    // A sparse edit or a reward can lead the last full progress report.
    std::optional<QuestStates> sent;
    bool fileNewer{};
    [[nodiscard]] const QuestStates& Reported(const ScriptViews& aViews) const;
    [[nodiscard]] const QuestStates& Latest(const ScriptViews& aViews) const;
};

enum class ScriptRead : uint8_t
{
    Sample,     // Check the fields, reusing a full read when available.
    Reward,     // An independent report has already been sent.
    Checkpoint  // A full read outside the field interval.
};

struct ScriptPlan
{
    ScriptHistory keep;
    ScriptUpdates rows;
    bool sheet{};
};

[[nodiscard]] ScriptPlan DecideScripts(ScriptHistory aHistory, ScriptViews aViews, const QuestStates& aSeen,
                                       ScriptRead aRead = ScriptRead::Sample, ProgressPlan aCheckpoint = {});

// A new guest needs a first local copy even if installation reproduced the selected character exactly.
[[nodiscard]] ProgressWork NextProgress(ProgressStamp aHandled, ProgressStamp aRevision, bool aHosting,
                                        ProgressFile aFile, ProgressBoundary aBoundary = ProgressBoundary::Playing,
                                        uint64_t aNow = 0, std::optional<uint64_t> aLastSkillRead = {},
                                        ProgressTrigger aTrigger = {});
[[nodiscard]] bool FullProgressRead(ProgressWork aWork, ActorLife aPrevious, ActorLife aCurrent) noexcept;
// The last file, full report and later script updates can all differ.
// No plan means a failed read. Do not consume the revision.
[[nodiscard]] std::optional<ProgressPlan> DecideProgress(const Character& aLast, const CharacterSheet& aReported,
                                                         const Character& aSeen, bool aHosting, ProgressFile aFile,
                                                         ProgressBoundary aBoundary = ProgressBoundary::Playing,
                                                         ProgressReports aReports = {});
[[nodiscard]] bool VerifyProgressFile(bool aHosting, ProgressBoundary aBoundary) noexcept;
[[nodiscard]] bool StoreProgress(ProgressPlan aPlan, std::optional<bool> aStored) noexcept;
} // namespace Coop
