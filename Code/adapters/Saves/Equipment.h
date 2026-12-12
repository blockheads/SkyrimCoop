#pragma once
#include <Values/Holdings.h>

namespace Coop::Native
{
enum class EquipmentAccess : uint8_t
{
    Busy,
    Unavailable,
    Observed,
    Issued
};

struct EquipmentRead
{
    EquipmentAccess access{};
    Bag bag;
    Bag aliases; // Ordinary-looking copies that carry an alias without the quest-object flag.
};

// Between frames, observe the full bag and issue at most one operation from that observation.
// Busy needs a fresh read. Issued says only that the call ran, so always read back its result.
[[nodiscard]] EquipmentRead ReadEquipment();
[[nodiscard]] EquipmentAccess UnequipStack(const Quantity& aWorn);
[[nodiscard]] EquipmentAccess SupplyStack(const Quantity& aCarried, const Quantity& aWorn);
[[nodiscard]] EquipmentAccess EquipStack(const Quantity& aCarried, const Quantity& aWorn);
} // namespace Coop::Native
