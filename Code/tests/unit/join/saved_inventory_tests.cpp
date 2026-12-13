#include <catch2/catch.hpp>
#include <join/rules/Arrival.h>
using namespace Coop;
TEST_CASE("Restore refuses contradictory inventory before touching the native game", "[save][req:features/session:R3]")
{
    WorldSave save;
    save.key = {WorldId{3}, ActionId{7}};
    save.story = StoryId{4};
    const SubjectId cup{8}, merchant{9};
    const ItemId mug{12};
    save.inventory.legacyStock.push_back({merchant, mug, 10, 2, 20});
    save.inventory.objects.push_back({cup, StackKey{mug}, true, {}, {cup}});
    save.inventory.legacyAliases.push_back({SubjectId{33}, merchant, mug});
    REQUIRE(ValidSave(save));

    SECTION("the same cup is present and absent")
    {
        save.inventory.objects.push_back({cup, StackKey{mug}, false, {}, {cup}});
    }
    SECTION("a merchant has two balances in the same save")
    {
        save.inventory.legacyStock.push_back({merchant, ItemId{13}, 11, 3, 21});
    }
    SECTION("a legacy save repeats the same quest stack")
    {
        save.inventory.legacyAliases.push_back({SubjectId{33}, cup, mug});
    }
    SECTION("a merchant lists an item twice")
    {
        save.inventory.legacyStock.push_back({merchant, mug, 11, 3, 20});
    }
    SECTION("a merchant has negative stock")
    {
        save.inventory.legacyStock.front().count = -2;
    }
    CHECK_FALSE(ValidSave(save));
}
