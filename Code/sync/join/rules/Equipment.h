#pragma once
#include <Values/Holdings.h>
#include <cstddef>
#include <optional>

namespace Coop
{
enum class EquipmentAction : uint8_t
{
    Ready,
    Unequip,
    Supply,
    Equip,
    Unavailable
};

struct EquipmentStep
{
    EquipmentAction action{};
    Quantity worn;    // Current for Unequip, required for Supply and Equip.
    Quantity carried; // Exact unworn source and how many are available now.
    size_t remaining{};
};

// Pass the last issued step's remaining bound on the next readable frame of this install.
// Ready means all actor rows match. Ordinary differences go to Inventory with the full observed bag.
[[nodiscard]] EquipmentStep DecideEquipment(const Bag& aSelected, const Bag& aObserved,
                                            std::optional<size_t> aPrevious = {}, const Bag& aAliases = {});
} // namespace Coop
