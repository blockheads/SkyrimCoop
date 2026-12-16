#pragma once
#include <mounts/MountTypes.h>
#include <party/ActivityTypes.h>
#include <variant>

namespace Coop
{
[[nodiscard]] RidePrompt DecideRidePrompt(std::optional<bool> aPlayer, std::optional<bool> aNative);
enum class HorseStep : uint8_t
{
    Ignore,
    Keep,
    Replace
};
struct HorseUpdate
{
    HorseStep step{};
    std::optional<ActorFacts> rider;
};
enum class Board : uint8_t
{
    Drive,
    ReplaceOfferAndDrive,
    Join
};
[[nodiscard]] PlayerId HorseWriter(const Horse* apHorse, ActorLife aBody, PlayerId aOwner);
[[nodiscard]] bool HorseChanged(const Horse* apCurrent, const HorseReport& aReport);
[[nodiscard]] HorseUpdate DecideHorseReport(PlayerId aHost, PlayerId aSender, const Horse* apCurrent,
                                            const HorseReport& aReport, ActorFacts aMount, ActorFacts aNpc,
                                            bool aNpcRetired);
[[nodiscard]] std::variant<Board, RideRefusal> DecideBoard(const Horse* apHorse, const ActorFacts& aMount,
                                                          const ActorFacts& aRider, PlayerId aSender,
                                                          const RidePress& aPress, const Boarding* apOffer);
[[nodiscard]] Resolution ResolveBoarding(PlayerId aSender, const Boarding& aOffer, const Horse& aHorse,
                                         const ActorFacts& aRider, const BoardingResult& aResult);
[[nodiscard]] Resolution ResolveStart(PlayerId aSender, const Horse& aHorse, const ActorFacts& aRider,
                                      const BoardingResult& aResult);
[[nodiscard]] bool OfferExpired(const SeatAttempt& aAttempt, uint64_t aNow);
[[nodiscard]] bool CanUseOffer(const Boarding& aOffer, const std::optional<RidePress>& aWaiting, const Horse* apHorse,
                               ActorLife aLocal, const SeatView& aSeen);
[[nodiscard]] bool MatchesStart(const RidePress& aPress, const Interaction& aLink);
[[nodiscard]] bool CanApproach(const SeatView& aSeen);
[[nodiscard]] bool CanBeginRide(const Horse* apHorse, ActorLife aHorse, ActorLife aLocal, ActorLife aRider);
[[nodiscard]] bool CanAdoptRide(WorldId aWorld, ActorLife aLocal, ActorLife aHorse, const SeatView& aSeen);
[[nodiscard]] bool CanBoardRide(const Horse* apHorse, ActorLife aHorse, ActorLife aDriver, PlayerId aPlayer,
                                ActorLife aLocal);
[[nodiscard]] bool RideStarted(WorldId aWorld, const RidePress& aPress, bool aStarted,
                               const std::optional<Interaction>& aLink);
} // namespace Coop
