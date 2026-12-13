#pragma once
#include <mounts/MountTypes.h>

namespace Coop
{
struct Reins
{
    bool restore{};
    std::optional<bool> steering;
};
struct SeatResolution
{
    std::optional<BoardingResult> report;
    bool clearAttempt{};
};
[[nodiscard]] Reins DecideReins(const Seat& aSeat, ActorLife aLocal, const SeatView& aSeen);
[[nodiscard]] bool MatchesNodes(WorldId aWorld, ActorLife aRider, ActorLife aHorse, const MountNodes& aNodes);
[[nodiscard]] bool Installed(const SeatView& aView);
[[nodiscard]] std::vector<Seat> Seats(const Horse& aHorse);
[[nodiscard]] SeatResolution ResolveSeat(const SeatAttempt& aAttempt, const SeatView& aSeen);
[[nodiscard]] bool HoldsSlot(const Seat& aSeat, const Interaction& aLink);
[[nodiscard]] std::optional<MountNodes> BoardingNodes(WorldId aWorld, ActorLife aRider, const Horse& aHorse,
                                                      const SeatView& aView);
[[nodiscard]] SeatStep DecidePassengerSeat(const Seat& aSeat, const SeatView& aView, std::optional<uint64_t> aPlayback,
                                           const Saddle* apLastAttempt);
} // namespace Coop
