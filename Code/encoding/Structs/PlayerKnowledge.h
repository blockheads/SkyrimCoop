#pragma once

#include <Structs/GameId.h>
#include <Wire/Archive.h>

#include <cstdint>
#include <vector>

struct PlayerKnowledge
{
    struct Ingredient
    {
        GameId Id;
        uint16_t Effects{};
        uint16_t Uses{};
        bool operator==(const Ingredient&) const = default;
        template <class TArchive> void Fields(TArchive& aArchive) noexcept { aArchive(Id, Effects, Uses); }
    };

    // Old character records have no snapshot; an empty new snapshot means nothing learned.
    bool Present{};
    std::vector<Ingredient> Ingredients;
    std::vector<GameId> Enchantments;
    bool operator==(const PlayerKnowledge&) const = default;
    template <class TArchive> void Fields(TArchive& aArchive) noexcept
    {
        aArchive(Wire::As<uint32_t>(Present));
        if (Present)
            aArchive(Wire::List(Ingredients, 0xFFFF), Wire::List(Enchantments, 0xFFFF));
    }
};
