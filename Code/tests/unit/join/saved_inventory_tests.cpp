#include <catch2/catch.hpp>
#include <join/Images.h>
#include <join/rules/Arrival.h>
#include <string_view>

using namespace Coop;

TEST_CASE("The v23 reader keeps earlier quest binding and merchant records aligned",
          "[save][records][req:features/session:R3]")
{
    // Captured with 0e0a583d4 before removing stock and trade packets. Keep the embedded zeros.
    static constexpr char bytes[] = "\x17\x03\x07\x04\x00\x00\x00\x00\x01\x21\x09\x0c\x02"
                                    "\x12\x18\x14\x04\x28\x00\x00\x00\x00\x00\x00\x00";
    constexpr std::string_view recorded{bytes, sizeof(bytes) - 1};
    const auto loaded = ReadRecords(recorded);
    REQUIRE(loaded);
    CHECK(loaded->version == 23);
    CHECK(loaded->key == SaveKey{WorldId{3}, ActionId{7}});
    CHECK(loaded->story == StoryId{4});
    CHECK(loaded->inventory.legacyAliases == std::vector<AliasStack>{{SubjectId{33}, SubjectId{9}, ItemId{12}}});
    CHECK(loaded->inventory.legacyStock == std::vector<SavedStock>{{SubjectId{9}, ItemId{12}, 10, 2, 20}});
    CHECK(WriteRecords(*loaded) == recorded);
}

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
