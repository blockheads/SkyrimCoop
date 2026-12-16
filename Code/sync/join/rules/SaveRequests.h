#pragma once

#include <cstdint>
#include <join/SaveTypes.h>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace Coop
{
[[nodiscard]] SaveIdentity IdentityForSave(SaveIdentity aCurrent, bool aGameModded) noexcept;
[[nodiscard]] bool CanRestoreIdentity(SaveIdentity aCurrent, SaveIdentity aBackup, bool aGameModded) noexcept;

enum class SaveMode : uint8_t
{
    Solo,
    Host,
    Guest
};

// Publish together. Change world on every replacement. A host publishes no records until this boundary is coherent.
struct SaveAccess
{
    SaveMode mode{};
    uint64_t world{};
    std::shared_ptr<const std::string> records;
    GuestSamples samples;
};

enum class SaveRequest : uint8_t
{
    Save,
    Console,
    Autosave,
    Quicksave,
    QueueAutosave,
    QueueQuicksave,
    Load,
    QueuedLoad,
    Private // A join image or solo backup in the current scratch slot.
};
enum class SaveAction : uint8_t
{
    Refuse,
    Forward,
    Write, // Run with the records pinned by this read.
    Defer,
    Cancel
};

enum class ScratchUse : uint8_t
{
    None,
    Load,
    Capture
};

[[nodiscard]] SaveAction DecideSaveRequest(SaveRequest aRequest, const SaveAccess& aAccess,
                                           std::optional<uint64_t> aDeferredWorld = {},
                                           ScratchUse aScratch = ScratchUse::None) noexcept;

enum class SaveFailure : uint8_t
{
    None,
    GuestSave,
    GuestLoad,
    NotReady,
    Busy,
    NativeFailed,
    RecordFailed,
    MissingRecord,
    CleaningUp,
    Question,
    Interrupted,
    Count
};

enum class RecordSource : uint8_t
{
    Solo,
    Party,
    Capture
};
struct SavePlan
{
    SaveRequest request{};
    SaveAction action{};
    SaveFailure failure{};
    bool checkHost{};
    RecordSource source{};
};
[[nodiscard]] SavePlan PlanSave(SaveRequest aRequest, const SaveAccess& aAccess, std::optional<uint64_t> aDeferredWorld,
                                ScratchUse aScratch, bool aCleaning, bool aWriting, bool aNamed) noexcept;
[[nodiscard]] bool ResetSaveNotice(const SaveAccess& aPrevious, const SaveAccess& aNext) noexcept;
[[nodiscard]] bool WithdrawOnLoad(SaveMode aMode) noexcept;
[[nodiscard]] bool CanPublishSave(const SaveAccess* apBoundary, const std::string* apRecords) noexcept;
[[nodiscard]] uint64_t DistributionHost(const SaveAccess& aAccess, LoadResult aLoad, bool aChanging, bool aTransfer,
                                        WorldId aGame) noexcept;
[[nodiscard]] uint32_t PinnedVersion(uint32_t aVersion, bool aCurrent) noexcept;
[[nodiscard]] SaveFailure DeniedSave(SaveRequest aRequest, SaveMode aMode) noexcept;
[[nodiscard]] SaveFailure DecideSaveResult(bool aSaved, bool aRecordRequired, std::optional<bool> aWritten,
                                           bool aInterrupted = false) noexcept;
[[nodiscard]] bool MayCloseGift(std::optional<SaveRequest> aRequest) noexcept;
[[nodiscard]] bool IsAutosave(SaveRequest aRequest) noexcept;

struct SaveRefusal
{
    bool clearFade{};
    std::string notice;
};

// Only for a posted refusal that still belongs to this world. The serial consumer remembers the first autosave.
[[nodiscard]] SaveRefusal ExplainRefusal(SaveRequest aRequest, SaveFailure aReason, bool aToldAutosave,
                                         std::string_view aChooser = {});

enum class GuestDeparture : uint8_t
{
    None,
    Quit,
    MainMenu,
    LostHost,
    FailedArrival
};
enum class ExitStep : uint8_t
{
    Playing,
    Wait,
    ReturnToMenu,
    Stalled,
    Finished
};

struct ExitFacts
{
    bool loading{};
    bool mainMenu{};
    uint32_t attempts{};  // Fades actually submitted for this departure.
    uint64_t elapsedMs{}; // Since the last submission.
};

struct GuestExit
{
    ExitStep step;
    std::string_view reason;

    [[nodiscard]] SaveMode Mode() const noexcept
    {
        return step == ExitStep::Finished ? SaveMode::Solo : SaveMode::Guest;
    }
};

// For a guest that entered play or has a pending departure. Keep the first cause until Finished.
[[nodiscard]] GuestExit DecideGuestExit(GuestDeparture aCause, ExitFacts aFacts) noexcept;
struct SaveBlock
{
    SaveFailure reason{};
    PlayerId chooser{};
    bool closeGift{};
};
[[nodiscard]] bool CanInspectSave(const SaveAccess* apPinned, bool aCurrent, bool aActing) noexcept;
[[nodiscard]] SaveBlock DecideHostSave(std::optional<PlayerId> aChooser, std::optional<bool> aScriptsPending,
                                       std::optional<SaveRequest> aRequest) noexcept;
} // namespace Coop
