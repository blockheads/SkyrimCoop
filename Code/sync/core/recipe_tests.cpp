// A player-made potion's id in the session (Recipe) and a game's book of them (RecipeBook,
// docs/design/crafted-potions.md).
#include <catch2/catch.hpp>

#include <core/RecipeBook.h>

#include <map>

namespace
{
const Inventory::EffectItem cFortify{25.f, 0, 60, 30.f, GameId(0, 0x3EAF3)};
const Inventory::EffectItem cRestore{50.f, 0, 0, 20.f, GameId(0, 0x3EB15)};
} // namespace

TEST_CASE("A recipe's id is the same in every game for the same potion", "[recipes]")
{
    const Recipe cBrewed{false, {cFortify, cRestore}};
    const GameId cId = RecipeId(cBrewed);
    CHECK(IsRecipeId(cId));
    CHECK(cId.ModId == Recipe::kModId);
    // Saves keep recipe ids: the hash never changes.
    const Recipe cKept{true, {Inventory::EffectItem{1.5f, 2, 3, 4.5f, GameId{0, 0x3EB01}}, Inventory::EffectItem{2.5f, 0, 60, 1.f, GameId{1, 9}}}};
    CHECK(RecipeId(cKept) == GameId(Recipe::kModId, 0x32A9EEA3));

    SECTION("its effects in another order (another game's form)")
    {
        const Recipe cOther{false, {cRestore, cFortify}};
        CHECK(SameRecipe(cOther, cBrewed));
        CHECK(RecipeId(cOther) == cId);
    }
    SECTION("another cost (a game's own, from its perks)")
    {
        Recipe other = cBrewed;
        other.Effects[0].RawCost = 99.f;
        CHECK(SameRecipe(other, cBrewed));
        CHECK(RecipeId(other) == cId);
    }
    SECTION("a poison of the same effects is another item")
    {
        Recipe poison = cBrewed;
        poison.IsPoison = true;
        CHECK_FALSE(poison == cBrewed);
        CHECK(RecipeId(poison) != cId);
    }
    SECTION("a stronger potion is another item")
    {
        Recipe stronger = cBrewed;
        stronger.Effects[0].Magnitude = 26.f;
        CHECK(RecipeId(stronger) != cId);
    }
    SECTION("a plugin's form id is never one")
    {
        CHECK_FALSE(IsRecipeId(GameId(0, 0x3EAF3)));
    }
}

TEST_CASE("A game's book keeps each recipe once, in the order learned", "[recipes]")
{
    RecipeBook book;
    const Recipe cPotion{false, {cFortify}};
    const Recipe cPoison{true, {cRestore}};
    CHECK(book.Learn(cPotion) == RecipeId(cPotion));
    CHECK(book.Learn(Recipe{false, {cFortify}}) == RecipeId(cPotion));
    book.Learn(cPoison);
    CHECK(book.Find(RecipeId(cPoison)) == cPoison);
    CHECK_FALSE(book.Find(GameId(0, 0x3EAF3)));

    SECTION("a game told some of them gets the rest, once")
    {
        size_t sent = 1;
        CHECK(book.Unsent(sent) == std::vector{cPoison});
        CHECK(sent == 2);
        CHECK(book.Unsent(sent).empty());
        size_t joiner = 0;
        CHECK(book.Unsent(joiner) == std::vector{cPotion, cPoison});
    }
    SECTION("an inventory's recipes: its items' and its weapons' coatings")
    {
        Inventory inventory;
        Inventory::Entry potions;
        potions.BaseId = RecipeId(cPotion);
        potions.Count = 3;
        Inventory::Entry sword;
        sword.BaseId = GameId(0, 0x12EB7);
        sword.Count = 1;
        sword.ExtraPoisonId = RecipeId(cPoison);
        inventory.Entries = {potions, sword, potions};
        CHECK(book.Of(inventory) == std::vector{cPotion, cPoison});
    }
}

TEST_CASE("A game's form for a recipe is made once, and again when it went", "[recipes]")
{
    RecipeBook book;
    const Recipe cPotion{false, {cFortify}};
    std::map<uint32_t, Recipe> forms; // the engine's created potions
    uint32_t next = 0xFF000800;
    int made = 0;
    const auto cRecipeOf = [&](uint32_t aForm) -> std::optional<Recipe> {
        const auto it = forms.find(aForm);
        return it != forms.end() ? std::optional(it->second) : std::nullopt;
    };
    const auto cMake = [&](const Recipe& acRecipe) {
        ++made;
        forms[next] = acRecipe;
        return next++;
    };

    CHECK(book.FormFor(RecipeId(cPotion), cRecipeOf, cMake) == 0); // not told it
    CHECK(made == 0);

    SECTION("the brewer's own form, learned with it")
    {
        forms[0xFF000812] = cPotion;
        book.Learn(cPotion, 0xFF000812);
        CHECK(book.FormFor(RecipeId(cPotion), cRecipeOf, cMake) == 0xFF000812);
        CHECK(made == 0);
    }
    SECTION("made here once, then that one")
    {
        book.Learn(cPotion);
        const uint32_t cForm = book.FormFor(RecipeId(cPotion), cRecipeOf, cMake);
        CHECK(book.FormFor(RecipeId(cPotion), cRecipeOf, cMake) == cForm);
        CHECK(made == 1);

        WHEN("the engine let the form go (nothing held it) or reused its id")
        {
            forms.erase(cForm);
            const uint32_t cAgain = book.FormFor(RecipeId(cPotion), cRecipeOf, cMake);
            CHECK(cAgain != 0);
            CHECK(made == 2);
            forms[cAgain] = Recipe{true, {cRestore}};
            CHECK(book.FormFor(RecipeId(cPotion), cRecipeOf, cMake) != cAgain);
            CHECK(made == 3);
        }
    }
}
