#pragma once
#include <join/PlayTypes.h>
#include <join/rules/JoinFailure.h>
#include <join/rules/SaveRequests.h>
#include <optional>
#include <span>
#include <string_view>

namespace Coop
{
enum class HostStep : uint8_t
{
    Play,
    Wait,
    Refused,
    Hold,
    Resume,
    LoadFailed,
    InvalidRecords
};

[[nodiscard]] JoinFailure CheckHosting(const PlayFrame& aFrame);
[[nodiscard]] HostStep DecideHostLoad(const PlayFrame& aFrame, bool aHeld) noexcept;
[[nodiscard]] bool LeftForMenu(const PlayFrame& aFrame, bool aInParty) noexcept;

struct Departure
{
    GuestDeparture cause{};
    bool changedRoom{};
    uint32_t fades{};
    uint64_t lastFade{};
    bool stalled{};
    std::optional<uint64_t> hostWaitingSince;
};

struct HostExit
{
    bool disconnect{};
    std::string_view notice;
};

[[nodiscard]] HostExit DecideHostExit(const Departure& aExit, const PlayFrame& aFrame, bool aPublished) noexcept;
[[nodiscard]] std::string_view HostRecordNotice() noexcept;

enum class DepartureStep : uint8_t
{
    Wait,
    Finish,
    RestoreBackup,
    RequestMenu,
    Stalled
};

[[nodiscard]] DepartureStep DecideDeparture(const Departure& aExit, const PlayFrame& aFrame, bool aGuest,
                                            bool aCreating) noexcept;
[[nodiscard]] std::string_view LoadRefusalNotice() noexcept;
[[nodiscard]] std::string_view BackupFailureNotice() noexcept;

enum class CaptureProgress : uint8_t { Block, StartGuest, WaitForItems, Read, StartAndRead };
[[nodiscard]] CaptureProgress ProgressAtFrame(const PlayFrame& aFrame, bool aInParty, bool aGuest);
struct QuitPlan
{
    bool playing{}, capture{}, warnIfMissing{};
};
[[nodiscard]] QuitPlan PlanQuit(const Departure& aExit, const PlayFrame& aFrame, bool aInParty, bool aHeld,
                                bool aGuest, bool aActive);
enum class AfterFlush : uint8_t { Host, FinishGuest, Disconnect };
[[nodiscard]] AfterFlush QuitAfterFlush(bool aHosting, GuestDeparture aCause, bool aInParty);
[[nodiscard]] bool ReadyForPlay(const PlayFrame& aFrame);
[[nodiscard]] bool EnableInput(const PlayFrame& aFrame, bool aInParty, bool aLeaving, bool aAccepting);
[[nodiscard]] bool RestorePicker(const PlayFrame& aFrame, bool aGuest, bool aOffer, bool aCreating, bool aChangedRoom);
enum class BackupReturn : uint8_t { Finish, Wait, Warn };
[[nodiscard]] BackupReturn AfterBackupLoad(LoadResult aResult);
[[nodiscard]] uint64_t PendingLobby(uint64_t aPrevious, std::span<const uint64_t> aRequests);
} // namespace Coop
