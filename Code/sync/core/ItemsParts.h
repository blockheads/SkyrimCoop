#pragma once

#include <Structs/ItemsPart.h>

#include <optional>

// An actor's items as a record part (docs/design/one-simulator.md, piece 3): made from its inventory, and a change
// merged onto the part held.
namespace ItemsParts
{
// One stack, whatever its charge: an enchanted weapon's charge falling with each hit is no change of items.
[[nodiscard]] bool SameStack(const Inventory::Entry& acLhs, Inventory::Entry aRhs) noexcept;
// Every stack of acNow, as a full part (stacks alike summed).
[[nodiscard]] ItemsPart Of(const Inventory& acNow) noexcept;
// What changed from acHeld (a full part) to acNow; none: nothing.
[[nodiscard]] std::optional<ItemsPart> Change(const ItemsPart& acHeld, const Inventory& acNow) noexcept;
// acHeld (full) with acChange applied: a full part.
[[nodiscard]] ItemsPart Merged(const ItemsPart& acHeld, const ItemsPart& acChange) noexcept;
} // namespace ItemsParts
