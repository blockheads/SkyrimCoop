#pragma once

#include <Wire/Message.h>
#include <Structs/WorldMessages.h>
#include <Structs/GameId.h>
#include <Structs/TimeModel.h>
#include <Wire/Buffer.h>

namespace Payloads
{
// The slowest clock the other players' games want: the receiving game runs no faster.
struct TimeScale
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Multiplier); }
    bool operator==(const TimeScale&) const noexcept = default;

    float Multiplier{1.f};
};
} // namespace Payloads
struct NotifyTimeScale final : MessageOf<Payloads::TimeScale, kNotifyTimeScale> {};

// How fast a player's game wants its clock to run (1 normal; a kill cam, Slow Time or a bow zoom slow it).
struct TimeScaleRequest final : MessageOf<Payloads::TimeScale, kTimeScaleRequest> {};

namespace Payloads
{
struct TimeSettings
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(timeModel); }
    bool operator==(const TimeSettings&) const noexcept = default;


    TimeModel timeModel;
};
} // namespace Payloads
struct NotifyTimeSettings final : MessageOf<Payloads::TimeSettings, kNotifyTimeSettings> {};

#pragma once


namespace Payloads
{
struct SetTimeCommand
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Wire::Bits<8>(Hours), Wire::Bits<8>(Minutes), Wire::Bits<32>(PlayerId));
    }
    bool operator==(const SetTimeCommand&) const noexcept = default;

    uint8_t Hours{};
    uint8_t Minutes{};
    uint32_t PlayerId{};
};
} // namespace Payloads
struct SetTimeCommandRequest final : MessageOf<Payloads::SetTimeCommand, kSetTimeCommandRequest> {};

namespace Payloads
{
struct WeatherChange
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id); }
    bool operator==(const WeatherChange&) const noexcept = default;

    GameId Id{};
};
} // namespace Payloads
struct NotifyWeatherChange final : MessageOf<Payloads::WeatherChange, kNotifyWeatherChange> {};

namespace Payloads
{
// A guest's player's weather region now (Sky::PlayerWeatherRegion; none: an interior without a sky, or none known).
struct WeatherRegion
{
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Region); }
    bool operator==(const WeatherRegion&) const noexcept = default;

    GameId Region{};
};
} // namespace Payloads
struct WeatherRegionRequest final : MessageOf<Payloads::WeatherRegion, kWeatherRegionRequest> {};

enum class WaitAction : uint8_t
{
    Start,
    Ready,
    Progress,
    Cancel,
    Failed
};
enum class WaitPhase : uint8_t
{
    Preparing,
    Running,
    Progress,
    Finished,
    Refused
};

namespace Payloads
{
// Only the host's game reports Progress; every player can cancel the current wait.
struct Wait
{
    WaitAction Action{WaitAction::Start};
    uint32_t Id{};
    uint32_t Hours{};            // Start: chosen hours
    uint32_t RemainingSeconds{}; // Progress: the native player's countdown, including partial hours
    bool Sleeping{};
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Wire::Bits<8>(Action), Id, Hours, RemainingSeconds, Sleeping);
    }
    bool operator==(const Wait&) const noexcept = default;
};
} // namespace Payloads
struct WaitRequest final : MessageOf<Payloads::Wait, kWaitRequest> {};

namespace Payloads
{
// Preparing opens and pauses every game; Running follows only after every menu is ready.
struct WaitState
{
    WaitPhase Phase{WaitPhase::Preparing};
    uint32_t Id{};
    uint32_t Hours{};
    uint32_t RemainingSeconds{};
    bool Sleeping{}; // The bed's player, and the host's party avatar for sleep events; other guests wait.
    bool Driver{};   // Only the host's native menu advances on its timer.
    TimeModel Calendar;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Wire::Bits<8>(Phase), Id, Hours, RemainingSeconds, Sleeping, Driver, Calendar);
    }
    bool operator==(const WaitState&) const noexcept = default;
};
} // namespace Payloads
struct NotifyWaitState final : MessageOf<Payloads::WaitState, kNotifyWaitState> {};

namespace Payloads
{
// Only the completed shared rest asks for this refresh; ordinary cell loads use CellStateRequest.
struct WaitWorldRequest
{
    uint32_t Id{};
    CellState State;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, State); }
    bool operator==(const WaitWorldRequest&) const noexcept = default;
};
} // namespace Payloads
struct WaitWorldRequest final : MessageOf<Payloads::WaitWorldRequest, kWaitWorldRequest> {};

namespace Payloads
{
struct WaitWorld
{
    uint32_t Id{};
    bool Last{true}; // A cell may need several bounded messages.
    ObjectChanges State;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Last, State); }
    bool operator==(const WaitWorld&) const noexcept = default;
};
} // namespace Payloads
struct NotifyWaitWorld final : MessageOf<Payloads::WaitWorld, kNotifyWaitWorld> {};
