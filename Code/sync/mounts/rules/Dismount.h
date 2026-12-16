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
[[nodiscard]] std::optional<ActorSample> LastHorseSample(const RideEnd& aEnd);

enum class BodyLoss : uint8_t
{
    None,
    CancelOffer, // The applicant left before taking the seat.
    RemoveHorse,
    EndRide,
    LeaveSeat
};
struct RideLoss
{
    BodyLoss step{};
    SubjectId horse{};
    PlayerId player{};
    ActionId boarding{};
};
// One body can hold an offer, a horse, the reins or a seat. Only the first of these ends.
[[nodiscard]] RideLoss DecideRideLoss(ActorLife aBody, const std::map<PlayerId, Boarding>& aOffers,
                                      const std::map<SubjectId, Horse>& aHorses);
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
