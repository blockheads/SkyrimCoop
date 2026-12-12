#pragma once
#include <join/SaveTypes.h>

namespace Coop::Native
{
// Between frames, observe the full bag and issue at most one operation from that observation.
// Busy needs a fresh read. Issued says only that the call ran, so always read back its result.
[[nodiscard]] EquipmentRead ReadEquipment();
[[nodiscard]] EquipmentAccess UnequipStack(const Quantity& aWorn);
[[nodiscard]] EquipmentAccess SupplyStack(const Quantity& aCarried, const Quantity& aWorn);
[[nodiscard]] EquipmentAccess EquipStack(const Quantity& aCarried, const Quantity& aWorn);
} // namespace Coop::Native
