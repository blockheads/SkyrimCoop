#pragma once
#include <inventory/AliasTypes.h>
#include <inventory/InventoryTypes.h>
#include <party/PaymentTypes.h>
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
[[nodiscard]] bool CanMove(const AliasMove& aMove, const Taker* apPlayer, const Taker* apHost,
                           const LooseItem* apCurrent);
[[nodiscard]] bool HoldersChanged(const AliasMove& aMove, const std::set<ItemId>& aChanged,
                                  std::span<const SubjectId> aAppeared);
[[nodiscard]] AliasStep ResolveAlias(const AliasWork* apPending, const AliasObservation& aSeen, bool aMirror = false);

enum class AliasEditStep : uint8_t
{
    Wait,
    Read,
    Done,
    Refresh
};
enum class AliasAudience : uint8_t
{
    Ignore,
    Host,
    Party
};
struct AliasResume
{
    AliasStep step{};
    AliasOperation operation{};
};

[[nodiscard]] AliasEditStep BeginAliasEdit(bool aMoving, bool aPort);
[[nodiscard]] AliasEditStep AfterAliasEdit(AliasAccess aResult);
[[nodiscard]] std::optional<AliasAccess> StartAliasPickup(const AliasMove& aMove, const std::optional<Bag>& aBefore);
[[nodiscard]] bool ReleaseAliasGrip(SubjectId aObject, std::optional<NativeGrip> aHeld);
[[nodiscard]] std::optional<AliasAccess> CheckAliasPickup(const AliasMove& aMove, const LocalObject& aSeen);
[[nodiscard]] AliasObservation InspectAlias(const AliasWork& aWork, const std::optional<Bag>& aBag,
                                            std::optional<bool> aSource);
[[nodiscard]] AliasAudience AcceptAliasEdit(PlayerId aSender, PlayerId aHost, const ObservedAlias& aReport,
                                            const Taker* apOwner, const Bag* apBag, const Bag* apHost);
[[nodiscard]] std::optional<AliasEdit> ChargeAlias(bool aWorld, Operation aOperation, ItemId aItem, uint32_t aCount,
                                                    const Bag* apPicker, const Bag* apHost);
[[nodiscard]] bool CanRunAlias(const AliasWork& aWork, const Taker* apPlayer, const Taker* apHost,
                               const LooseItem* apCurrent);
[[nodiscard]] AliasStep WakeAlias(AliasStep aStep, const AliasMove& aMove, bool aReadersFinished,
                                  const std::set<ItemId>& aChanged, std::span<const SubjectId> aAppeared);
[[nodiscard]] AliasResume ResumeAlias(AliasStep aStep, const AliasWork& aWork, const Taker* apPlayer,
                                      const Taker* apHost, const LooseItem* apCurrent, bool aReadersFinished,
                                      const std::set<ItemId>& aChanged, std::span<const SubjectId> aAppeared);
} // namespace Coop
