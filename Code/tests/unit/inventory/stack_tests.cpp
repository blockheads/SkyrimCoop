#include <catch2/catch.hpp>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Take.h>
#include <limits>
using namespace Coop;

TEST_CASE("Tempering one of two swords leaves one plain and one tempered", "[ItemChanges][req:features/items:E3]")
{
    StackKey plain{ItemId{0x12EB7}};
    plain.name = "[Q] Iron Sword";
    auto tempered = plain;
    tempered.health = 1.2f;
    const Bag before{{plain, 2}};
    const Bag after{{plain, 1}, {tempered, 1}};
    CHECK(StackChanges(before, after) == std::vector<Amount>{{plain, -1}, {tempered, 1}});
    CHECK(StackChanges(before, before).empty());
}

TEST_CASE("Removing a named stack without a list still reports its name", "[ItemChanges][req:features/items:E14]")
{
    const StackKey loose{ItemId{0x747FB}};
    auto named = loose;
    named.name = "[Q] Bucket";
    auto worn = named;
    worn.worn = true;
    const Bag before{{loose, 1}, {named, 1}, {worn, 1}};
    CHECK(StackChanges(before, {{worn, 1}}) == std::vector<Amount>{{loose, -1}, {named, -1}});
}

TEST_CASE("A pickup needs the same live list and room for the whole count", "[stack][req:features/items:E17]")
{
    const Quantity approved{ItemId{5}, 20};
    LocalObject seen{{}, true, approved};
    CHECK(DecidePickup(approved, seen, INT32_MAX - 20) == PickupStep::Collect);
    CHECK(DecidePickup(approved, seen, INT32_MAX - 19) == PickupStep::Reject);
    CHECK(DecidePickup(approved, {}, 0) == PickupStep::Wait);
    CHECK(DecidePickup(approved, {{}, true}, 0) == PickupStep::Reject);
    CHECK(DecidePickup(approved, {{}, false}, 0) == PickupStep::Reject);
    seen.stack->count = 19;
    CHECK(DecidePickup(approved, seen, 0) == PickupStep::Reject);
    seen.stack = approved;
    seen.stack->item.owner = ItemId{42};
    CHECK(DecidePickup(approved, seen, 0) == PickupStep::Reject);
}

TEST_CASE("Invalid stack metadata cannot be awarded", "[stack][ItemChanges]")
{
    const Taker player{{SubjectId{8}, LifeId{1}}};
    LooseItem item{SubjectId{2}, ItemId{5}, true};
    const Take tap{item.object, player.body};
    SECTION("nonfinite temper")
    {
        item.item.health = std::numeric_limits<float>::quiet_NaN();
    }
    SECTION("negative charge")
    {
        item.item.charge = -1.f;
    }
    SECTION("invalid soul")
    {
        item.item.soul = 6;
    }
    SECTION("missing effect")
    {
        item.item.effects.emplace_back();
    }
    SECTION("nonfinite effect")
    {
        item.item.effects.push_back({ItemId{21}, std::numeric_limits<float>::infinity()});
    }
    SECTION("zero count")
    {
        item.count = 0;
    }
    CHECK(std::get<Reason>(DecideTake(&player, &item, tap, 0)) == Reason::Gone);
}
