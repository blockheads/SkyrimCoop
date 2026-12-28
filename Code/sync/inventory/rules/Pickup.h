#pragma once
#include <inventory/InventoryTypes.h>
#include <variant>

namespace Coop
{
[[nodiscard]] bool CanSeed(const Taker& aTaker, const Bag& aBag);
[[nodiscard]] bool Eligible(const Taker* apPlayer, ActorLife aActor);
[[nodiscard]] std::optional<Reason> RefuseTap(const Taker* apPlayer, const LooseItem* apKnown, const Take& aTap);
// Skyrim already ran the scripts for the host's own player. A guest's press and grab reach them here.
[[nodiscard]] bool LeftToScript(bool aHostPlayer, SubjectId aObject, const LocalObject& aSeen);
[[nodiscard]] bool TellGrab(bool aHostPlayer, const Taker* apPlayer, const LooseItem* apKnown, const ScriptGrab& aGrab);
[[nodiscard]] std::variant<Taken, Unavailable> DecideTake(PlayerId aSender, const Taker* apPlayer,
                                                          const LooseItem* apItem, const Take& aTap, int32_t aHeld);

enum class RollStep : uint8_t
{
    Reject,
    Wait,
    Match,
    Take
};
// The host's pick reaches a loaded leveled item this game shows with its own pick: never taken, never a held item.
[[nodiscard]] RollStep DecideHostPick(SubjectId aObject, ItemId aBase, const LocalObject& aLocal);
[[nodiscard]] RollStep DecideRoll(SubjectId aObject, const RollCorrection& aRoll, const LocalObject& aLocal,
                                  ActorLife aActor);
[[nodiscard]] std::optional<LooseItem> ResolvePlaced(SubjectId aObject, const LooseItem* apKnown,
                                                     std::optional<LooseItem> aSeen);
[[nodiscard]] Receipt DecideReceipt(PlayerId aHere, const LooseItem* apKnown, const Taken& aTaken);
[[nodiscard]] PickupStep DecidePickup(const Quantity& aStack, const LocalObject& aSeen, int32_t aHeld);
} // namespace Coop
