#pragma once
#include <movement/OverlapTypes.h>

namespace Coop
{
// A zero arrival just refreshes existing pairs. Walking back onto the spot cannot start one.
[[nodiscard]] PlayerOverlaps DecideOverlaps(const PlayerOverlaps& aPrevious, const PlayerCapsules& aPlayers,
                                            uint64_t aArriving, std::span<const RiderContact> aContacts = {});
// Two collision filter infos that pass through one another: two capsules of a shared pair, or a landing rider's
// capsule and the bodies of whoever still sits on the horse it left.
[[nodiscard]] bool PassesThrough(const PlayerOverlaps& aOverlaps, uint32_t aFirst, uint32_t aSecond);
// A capsule keeps the bodies it already overlaps until it is filtered again: when its landing starts or ends.
[[nodiscard]] bool LandingChanged(const PlayerOverlaps* apBefore, const PlayerOverlaps* apAfter, uint64_t aRider);
} // namespace Coop
