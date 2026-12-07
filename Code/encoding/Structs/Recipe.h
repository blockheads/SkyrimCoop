#pragma once

#include <Structs/Inventory.h>
#include <Wire/Archive.h>

#include <vector>

// A player-made potion or poison (BGSCreatedObjectManager's AddPotion 36167, AddPoison 36168). Each game makes its own
// form for it, so the session names it by its recipe (docs/design/crafted-potions.md; its id and sameness:
// sync/core/RecipeBook.h).
struct Recipe
{
    // A recipe id's ModId, no plugin's (ToGame gives 0); its BaseId is a hash of the recipe.
    static constexpr uint32_t kModId = 0xFFFFFFFE;

    bool IsPoison{};
    std::vector<Inventory::EffectItem> Effects; // in its form's order

    bool operator==(const Recipe&) const noexcept = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Wire::Bits<1>(IsPoison), Wire::List(Effects, 0xFF)); }
};
