#pragma once
#include <mounts/MountTypes.h>
#include <span>

namespace Coop
{
// What this player's own ride input, offer and installed links do next.
[[nodiscard]] bool CanPressRide(const RideDesk& aDesk, const Horse* apHorse, ActorLife aHorse, ActorLife aLocal,
                                ActorLife aRider);
[[nodiscard]] bool CanPressSeat(const RideDesk& aDesk, const Horse* apHorse, ActorLife aHorse, ActorLife aDriver,
                                PlayerId aPlayer, ActorLife aLocal);
[[nodiscard]] bool CanReserveSeat(const RideDesk& aDesk);

struct StartPlan
{
    bool withdrawOffer{};
    bool request{};
    DriverPhase phase{};
};
// A native start from an earlier life is released without asking the host.
[[nodiscard]] StartPlan DecideStart(const RideStart& aStart, const SeatAttempt* apAttempt, ActorLife aLocal);
[[nodiscard]] bool CanSendPress(const RidePress& aPress, ActorLife aLocal);

enum class AdoptStep : uint8_t
{
    Ignore,
    Report,
    Adopt
};
// Discover the horse first. Its empty period supplies the same authority check as a new ride.
[[nodiscard]] AdoptStep DecideAdoption(WorldId aWorld, ActorLife aLocal, const HorseReport& aReport,
                                       const Horse* apCurrent, const SeatView& aSeen);

// Skyrim still has the local player in this saddle. The right to send the horse belongs to HorseWriter.
[[nodiscard]] std::optional<ActorLife> AttachedHorse(const RideStart* apStart, const RideLink* apLink,
                                                     const Horse* apLinkHorse, ActorLife aLocal);
[[nodiscard]] bool RidesAlong(const RideLink* apLink, ActorLife aLocal);

struct DetachFacts
{
    WorldId world{};
    ActorLife local;
    const RideLink* row{};
    const RideStart* start{};
    const SeatAttempt* attempt{};
    const BoardingResult* result{};
    const Horse* horse{};
};
struct DetachPlan
{
    bool detachDriver{};
    bool cancelOffer{};
    bool endLink{};
    bool refuseResult{};
    std::optional<ActionId> end;
};
[[nodiscard]] DetachPlan DecideDetach(const Interaction& aLink, const DetachFacts& aFacts);
[[nodiscard]] SeatOutcome FinalOutcome(const BoardingResult& aResult, const SeatAttempt* apAttempt);

enum class RideOfferStep : uint8_t
{
    Ignore,
    Decline,
    Wait
};
[[nodiscard]] RideOfferStep DecideOffer(const Boarding& aOffer, PlayerId aPlayer,
                                        const std::optional<RidePress>& aWaiting, bool aStarting);

enum class GrantStep : uint8_t
{
    Keep,
    Grant,
    Accept,
    Refuse
};
[[nodiscard]] GrantStep DecideGrant(const RideStart& aStart, const Horse& aHorse, PlayerId aPlayer, ActorLife aLocal);
[[nodiscard]] GrantStep DecideSeatGrant(const SeatAttempt& aAttempt, const Horse& aHorse, PlayerId aPlayer);
[[nodiscard]] bool LosesBody(const RidePress& aPress, ActorLife aRetired);

// A passenger or a refused driver never keeps the reins of the horse.
[[nodiscard]] bool DropsReins(const SeatView& aSeen, const std::optional<Interaction>& aLink);
[[nodiscard]] bool DropsReins(const SeatView& aSeen, ActionId aBoarding);

[[nodiscard]] bool CanPresentSeat(const Seat& aSeat, const RideStart* apStart, const RideLink* apLink);
// Skyrim itself creates the local player's interaction. A missing one cannot be rebuilt here.
[[nodiscard]] bool CanLinkSeat(const Seat& aSeat, ActorLife aLocal, const SeatView& aSeen);

// Detach can run inside quick seating. Either binding may survive the native interaction.
[[nodiscard]] std::vector<Saddle> OrphanedBindings(const SeatView& aSeen, ActionId aAction);
enum class BindingStep : uint8_t
{
    Keep,
    Settle,
    Release
};
[[nodiscard]] BindingStep DecideBinding(const RideLink& aRecord, const SeatView& aSeen);

struct CleanupEnd
{
    bool forget{};
    bool landCopy{};
};
// A copy can leave during the exit clip, on a forced stop, or in Skyrim before this frame.
[[nodiscard]] CleanupEnd DecideCleanupEnd(bool aForgetting, const RideLink& aRecord, LinkPhase aBefore, bool aLinked,
                                          ActorLife aLocal);
[[nodiscard]] bool NeedsPassengerLanding(const RideLink& aRecord, const SeatView& aSeen, ActorLife aLocal);

// Native callbacks. Each answer uses only what the callback saw.
[[nodiscard]] bool CanOfferSeat(bool aDeadHorse, bool aRiding);
[[nodiscard]] bool AsksForRide(const std::optional<RidePress>& aApproach, ActorLife aHorse, ActorLife aRider,
                               ActorLife aPlayer);
[[nodiscard]] bool WatchesLink(bool aInstalling, ActorLife aRider, ActorLife aPlayer);
[[nodiscard]] std::optional<LinkClaim> ClaimLink(const LinkSeen& aSeen);
[[nodiscard]] HorseSighting DecideHorseSighting(const HorseReading& aSeen, ActorLife aPlayer);
[[nodiscard]] SaddleExit DecideSaddleExit(const SaddleReading& aSeen);
// The passengers leave first, while the driver still holds the mount.
[[nodiscard]] std::vector<Interaction> DismountOrder(std::span<const SeatedRider> aRiders);
} // namespace Coop
