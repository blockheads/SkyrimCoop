#pragma once
#include <span>
#include <string>
#include <string_view>
#include <travel/TravelTypes.h>

namespace Coop
{
[[nodiscard]] std::optional<TravelCell> GridCell(const Location& aPlace);
[[nodiscard]] bool ValidDestination(const Destination& aTarget);
[[nodiscard]] bool ValidArrival(const Destination& aTarget);
[[nodiscard]] bool InLandscape(const Landscape& aMap, const Destination& aTarget);
[[nodiscard]] bool SameArea(const Landscape& aMap, const Destination& aHere, const Destination& aTarget);
[[nodiscard]] bool OnDestination(const Destination& aHere, const Destination& aTarget);
[[nodiscard]] TravelBlock CheckTravel(const std::optional<TravelConditions>& aConditions);
struct FastTravelDecision
{
    TravelOrder order{TravelOrder::Check};
    PlayerId blocker{};
    TravelBlock block{};
};
[[nodiscard]] FastTravelDecision DecideFastTravel(std::span<const PlayerId> aFighting, PlayerId aWaiting,
                                                  uint64_t aSince, uint64_t aNow);
[[nodiscard]] std::string TravelRefusal(std::string_view aName, TravelBlock aReason);
[[nodiscard]] bool HoldsMove(const TravelRequest& aRequest);
[[nodiscard]] bool NewDeparture(const TravelRequest& aRequest, const Traveler& aMember, uint64_t aPrevious);
[[nodiscard]] TravelOrder DecideDeparture(const TravelRequest& aRequest, const Destination& aHost,
                                          const Landscape& aMap);
[[nodiscard]] bool AwaitingLeader(TravelOrder aOrder);
[[nodiscard]] bool LeadsArrival(const Journey& aTrip, PlayerId aPlayer, const TravelRequest& aReport);

enum class OrderStep : uint8_t
{
    Ignore,
    Check,
    Release,
    Refuse,
    Lead,
    Follow,
    Cancel,
    Deed,
    Settle
};
[[nodiscard]] OrderStep DecideOrder(const Journey& aOrder, PlayerId aLocal, ActionId aLatest, const Landing* apMove,
                                    ActionId aLastDeed = {});

enum class TravelLandingStep : uint8_t
{
    Wait,
    Follow,
    Align,
    Done
};
[[nodiscard]] TravelLandingStep DecideLanding(const Landing& aMove, const std::optional<Destination>& aHere,
                                              uint64_t aNow, bool aRiding = false);
} // namespace Coop
