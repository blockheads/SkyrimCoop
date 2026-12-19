#include <adapters/Inventory/PlacedOwnership.h>
#include <catch2/catch.hpp>
#include <fake/FakePlacedItem.h>

using namespace Coop;

TEST_CASE("A placed item's own owner overrides its cell's, and an unowned item is no theft",
          "[CrimeRules][cell-owner][req:features/crime:R1]")
{
    constexpr ItemId inn{0x8440a}, lucan{0x1348b}, none{};
    const FakePlacedItem innGold{.cell = inn}, lucansRoll{.own = lucan, .cell = inn}, wildFlower{};

    // An item without its own owner is its cell's (20194): taking it is a theft unless the taker is of that faction.
    const auto* innOwner = Native::TheftOwner(innGold);
    REQUIRE(innOwner);
    CHECK(*innOwner == inn);
    CHECK(Native::PickupTheft(innGold, &none));
    CHECK_FALSE(Native::PickupTheft(innGold, &inn));

    // Its own owner overrides the cell's: the inn's faction may not take Lucan's item there.
    const auto* rollOwner = Native::TheftOwner(lucansRoll);
    REQUIRE(rollOwner);
    CHECK(*rollOwner == lucan);
    CHECK(Native::PickupTheft(lucansRoll, &inn));
    CHECK_FALSE(Native::PickupTheft(lucansRoll, &lucan));

    // Neither owned nor in an owned cell: never a theft.
    CHECK(Native::TheftOwner(wildFlower) == nullptr);
    CHECK_FALSE(Native::PickupTheft(wildFlower, &none));
    CHECK_FALSE(Native::PickupTheft(wildFlower, &inn));
}
