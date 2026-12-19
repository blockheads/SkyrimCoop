#include <adapters/Inventory/PlacedOwnership.h>
#include <catch2/catch.hpp>
#include <fake/FakePlacedItem.h>

using namespace Coop;

TEST_CASE("A placed item's own owner overrides its cell's, and an unowned item is no theft",
          "[CrimeRules][cell-owner][req:features/crime:R1]")
{
    constexpr ItemId inn{0x8440a}, lucan{0x1348b}, none{};
    // An item without its own owner is its cell's (20194): taking it is a theft unless the taker is of that faction.
    CHECK(*Native::TheftOwner(FakePlacedItem{.cell = inn}) == inn);
    CHECK(Native::PickupTheft(FakePlacedItem{.cell = inn}, &none));
    CHECK_FALSE(Native::PickupTheft(FakePlacedItem{.cell = inn}, &inn));
    // Its own owner overrides the cell's: the inn's faction may not take Lucan's item there.
    CHECK(*Native::TheftOwner(FakePlacedItem{.own = lucan, .cell = inn}) == lucan);
    CHECK(Native::PickupTheft(FakePlacedItem{.own = lucan, .cell = inn}, &inn));
    CHECK_FALSE(Native::PickupTheft(FakePlacedItem{.own = lucan, .cell = inn}, &lucan));
    // Neither owned nor in an owned cell: never a theft.
    CHECK(Native::TheftOwner(FakePlacedItem{}) == nullptr);
    CHECK_FALSE(Native::PickupTheft(FakePlacedItem{}, &none));
    CHECK_FALSE(Native::PickupTheft(FakePlacedItem{}, &inn));
}
