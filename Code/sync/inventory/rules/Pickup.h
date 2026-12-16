#pragma once
#include <inventory/InventoryTypes.h>
#include <variant>

namespace Coop
{
enum class PickupInput : uint8_t
{
    Native,
    Suppress,
    Request
};
[[nodiscard]] PickupInput InterceptPickup(bool aControl, std::optional<SubjectId> aId, int32_t aCount);
[[nodiscard]] bool CanSeed(const Taker& aTaker, const Bag& aBag);
[[nodiscard]] bool Eligible(const Taker* apPlayer, ActorLife aActor);
[[nodiscard]] std::optional<Reason> RefuseTap(const Taker* apPlayer, const LooseItem* apKnown, const Take& aTap);
[[nodiscard]] std::variant<Taken, Unavailable> DecideTake(PlayerId aSender, const Taker* apPlayer,
                                                          const LooseItem* apItem, const Take& aTap, int32_t aHeld);

enum class RollStep : uint8_t
{
    Reject,
    Wait,
    Match,
    Take
};
[[nodiscard]] RollStep DecideRoll(SubjectId aObject, const RollCorrection& aRoll, const LocalObject& aLocal,
                                  ActorLife aActor);
[[nodiscard]] std::optional<LooseItem> ResolvePlaced(SubjectId aObject, const LooseItem* apKnown,
                                                     std::optional<LooseItem> aSeen);
[[nodiscard]] Receipt DecideReceipt(PlayerId aHere, const LooseItem* apKnown, const Taken& aTaken);
[[nodiscard]] PickupStep DecidePickup(const Quantity& aStack, const LocalObject& aSeen, int32_t aHeld);

[[nodiscard]] std::optional<Reason> BeginTake(const Taker* apPlayer, const LooseItem* apKnown, const Take& aTap,
                                              bool aPending);
[[nodiscard]] bool ReadKeyName(const StackKey& aItem);
[[nodiscard]] std::optional<Reason> RefuseBinding(const Taker* apHost, bool aPending);
} // namespace Coop
