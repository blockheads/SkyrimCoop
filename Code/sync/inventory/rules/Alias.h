#pragma once
#include <inventory/AliasTypes.h>
#include <inventory/InventoryTypes.h>
#include <set>
#include <span>

namespace Coop
{
[[nodiscard]] AliasStack PlacedAlias(SubjectId aObject, const StackKey& aItem);
[[nodiscard]] int64_t BoundCount(const Bag& aBag, const StackKey& aItem);
[[nodiscard]] std::optional<AliasEdit> ChangedAlias(const InventoryView& aView, const StackKey& aBefore,
                                                     const Bag& aNow);
[[nodiscard]] std::optional<AliasEdit> MatchAliasEdit(const Bag& aBag, const AliasEdit& aEdit);
[[nodiscard]] std::optional<AliasEdit> LastAlias(const Bag& aBag, ItemId aItem);
[[nodiscard]] bool CanReportBinding(const Bag& aHost, const Bag& aPlayer, const Amount& aChange);
[[nodiscard]] bool NewlyHeld(const AliasStack* apOld, const AliasStack& aList);
[[nodiscard]] AliasStart DecideAlias(const Taker* apPlayer, const AliasStack* apStack, const AliasTake& aRequest,
                                     bool aPending);
[[nodiscard]] bool CanMove(const AliasMove& aMove, const Taker* apPlayer, const Taker* apHost,
                           const AliasStack* apCurrent);
[[nodiscard]] bool HoldersChanged(const AliasMove& aMove, const std::set<ItemId>& aChanged,
                                  std::span<const SubjectId> aAppeared);
[[nodiscard]] AliasStep ResolveAlias(const AliasWork* apPending, const AliasObservation& aSeen, bool aMirror = false);
} // namespace Coop
