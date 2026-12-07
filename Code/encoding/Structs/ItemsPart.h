#pragma once

#include <Wire/Archive.h>

#include <Structs/Inventory.h>


// An actor's items as its owner declares them (docs/design/one-simulator.md, piece 3): its stacks by count, worn flags
// and all, and its hands' spells. Full: every stack (a spawn, an ask); else only the stacks that changed, each at its
// new count (0: gone). Made and merged by sync/core/ItemsParts.h.
struct ItemsPart
{
    bool operator==(const ItemsPart&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Full, Items); }

    bool Full{};
    Inventory Items;
};
