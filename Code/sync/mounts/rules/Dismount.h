#pragma once
#include <mounts/MountTypes.h>

namespace Coop
{
enum class RideExit : uint8_t
{
    Ignore,
    EndRide,
    RemovePassenger
};
enum class LinkStep : uint8_t
{
    Keep,
    LeaveSaddle,
    WaitForExit,
    Stop,
    Forget
};
enum class LandingStep : uint8_t
{
    Wait,
    Done,
    Stand
};
struct LinkCleanup
{
    LinkStep step{LinkStep::Keep};
    bool releaseBindings{};
    bool endHorsePair{};
    std::optional<ExitProgress> exit;
};

[[nodiscard]] RideExit DecideRideEnd(PlayerId aSender, const Horse& aHorse, const RideEnd& aEnd);
// Only this game's passenger gets off with no exit clip, whether its own key or the driver's exit put it off.
[[nodiscard]] bool StartsLanding(const RideLink& aRecord, ActorLife aLocal);
// A rider with no exit clip drops where it sat: through this horse, never onto its back. Copies always; of this game's
// own riders only a passenger.
[[nodiscard]] bool DropsThroughHorse(const RideLink& aRecord, ActorLife aLocal);
// A landing keeps how far its rider has come down and how long it has stood still.
[[nodiscard]] PassengerLanding FollowLanding(PassengerLanding aLanding, float aHeight, uint64_t aNow);
[[nodiscard]] LandingStep DecideLanding(const PassengerLanding& aLanding, const SeatView& aSeen, uint64_t aNow);
[[nodiscard]] std::optional<ActionId> DetachedRide(const Horse* apHorse, const Interaction& aLink);
[[nodiscard]] DriverPhase RefuseDriver(DriverPhase aPhase);
[[nodiscard]] DriverPhase DetachDriver(DriverPhase aPhase);
[[nodiscard]] std::optional<SeatOutcome> ResolveDriver(const RideStart& aStart, const SeatView& aSeen);
[[nodiscard]] RefusedStep DecideRefusedRide(const RidePress& aPress, const std::optional<Interaction>& aOriginal,
                                            const SeatView& aSeen, bool aEnded);
[[nodiscard]] bool CanEndHorsePair(const RideLink& aRecord, const SeatView& aSeen, const Horse* apHorse,
                                   const std::optional<RideStart>& aStart, bool aClosing);
[[nodiscard]] LinkCleanup DecideCleanup(const RideLink& aRecord, const SeatView& aSeen, const Horse* apHorse,
                                        const std::optional<RideStart>& aStart,
                                        const std::optional<SeatAttempt>& aAttempt,
                                        std::optional<ExitProgress> aReplay = {});
} // namespace Coop
