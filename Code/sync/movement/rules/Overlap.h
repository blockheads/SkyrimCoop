#pragma once
#include <movement/OverlapTypes.h>

namespace Coop
{
// A zero arrival just refreshes existing pairs. Walking back onto the spot cannot start one.
[[nodiscard]] PlayerOverlaps DecideOverlaps(const PlayerOverlaps& aPrevious, const PlayerCapsules& aPlayers,
                                            uint64_t aArriving, std::span<const RiderContact> aContacts = {});
} // namespace Coop
