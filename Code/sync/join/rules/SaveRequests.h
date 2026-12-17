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
    Journal, // UI callback, before a new save or the entire overwrite operation.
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

[[nodiscard]] SaveAction DecideSaveRequest(SaveRequest aRequest, const SaveAccess& aAccess,
                                           std::optional<uint64_t> aDeferredWorld = {}) noexcept;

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

[[nodiscard]] SaveFailure DeniedSave(SaveRequest aRequest, SaveMode aMode) noexcept;
[[nodiscard]] SaveFailure DecideSaveResult(bool aSaved, bool aRecordRequired, std::optional<bool> aWritten) noexcept;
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
} // namespace Coop
