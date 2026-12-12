#pragma once
#include <inventory/AliasTypes.h>
#include <inventory/InventoryTypes.h>

namespace Coop
{
[[nodiscard]] AliasStack PlacedAlias(SubjectId aObject, const StackKey& aItem);
[[nodiscard]] int64_t BoundCount(const Bag& aBag, const StackKey& aItem);
[[nodiscard]] bool CanReportBinding(const Bag& aHost, const Bag& aPlayer, const Amount& aChange);
[[nodiscard]] bool NewlyHeld(const AliasStack* apOld, const AliasStack& aList);
[[nodiscard]] AliasStart DecideAlias(const Taker* apPlayer, const AliasStack* apStack, const AliasTake& aRequest,
                                     bool aPending);
[[nodiscard]] bool CanMove(const AliasMove& aMove, const Taker* apPlayer, const Taker* apHost,
                           const AliasStack* apCurrent);
[[nodiscard]] AliasStep ResolveAlias(const AliasWork* apPending, const AliasObservation& aSeen, bool aMirror = false);
} // namespace Coop
