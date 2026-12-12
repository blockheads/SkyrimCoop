#pragma once
#include <inventory/AliasTypes.h>
#include <inventory/InventoryTypes.h>

namespace Coop
{
[[nodiscard]] AliasStart DecideAlias(const Taker* apPlayer, const AliasStack* apStack, const AliasTake& aRequest,
                                     bool aPending);
[[nodiscard]] bool CanMove(const AliasMove& aMove, const Taker* apPlayer, const Taker* apHost,
                           const AliasStack* apCurrent);
[[nodiscard]] AliasStep ResolveAlias(const AliasWork* apPending, const AliasObservation& aSeen);
} // namespace Coop
