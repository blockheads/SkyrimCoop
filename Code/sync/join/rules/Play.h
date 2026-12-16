#pragma once
#include <join/PlayTypes.h>
#include <join/rules/JoinFailure.h>
#include <join/rules/SaveRequests.h>
#include <optional>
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
} // namespace Coop
