#pragma once
#include <inventory/InventoryTypes.h>

namespace Coop
{
[[nodiscard]] bool MatchesDrop(const Amount& aLoss, const Quantity& aStack);
[[nodiscard]] std::optional<Quantity> ApproveDrop(const Taker* apPlayer, const Report& aReport, int32_t aAccepted);
[[nodiscard]] SubjectId DropId(ActionId aAction);
} // namespace Coop
