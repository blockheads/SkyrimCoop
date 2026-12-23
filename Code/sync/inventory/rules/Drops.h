#pragma once
#include <inventory/InventoryTypes.h>

namespace Coop
{
[[nodiscard]] bool MatchesDrop(const Amount& aLoss, const Quantity& aStack);
[[nodiscard]] std::optional<Quantity> ApproveDrop(const Taker* apPlayer, const Report& aReport, int32_t aAccepted);
[[nodiscard]] Pose SavedDropPose(Pose aPose);
[[nodiscard]] std::optional<LooseItem> ItemForSave(const LooseItem& aItem, InventoryImage aImage, uint32_t aForm);
[[nodiscard]] uint32_t DropImage(const LooseItem& aItem, uint32_t aBoundForm);
// An item the host's game removed, unless a pickup already took it or is about to.
[[nodiscard]] bool LeavesWorld(const LooseItem* apKnown, bool aPendingPickup);
[[nodiscard]] bool LeavesWorld(const Deletion& aDeletion, const LooseItem* apKnown, bool aPendingPickup);
[[nodiscard]] bool DropGone(const LooseItem& aItem, bool aRemoved, bool aPendingPickup);
[[nodiscard]] bool ReusedDropImage(SubjectId aExisting, const LooseItem& aItem, uint32_t aBoundForm,
                                   SubjectId aIncoming, uint32_t aForm);
} // namespace Coop
