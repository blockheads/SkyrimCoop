#include <catch2/catch.hpp>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Take.h>
#include <limits>
#include <party/rules/Payment.h>
#include <type_traits>
using namespace Coop;
static_assert(!std::is_convertible_v<ItemId, StackKey>);

TEST_CASE("A form total spans exact stacks and a debit retains every stack's metadata", "[ItemChanges]")
{
    const ItemId id{19};
    const StackKey plain{id};
    auto named = plain;
    named.name = "Wedding ring";
    const Bag bag{{plain, INT32_MAX}, {named, 2}, {StackKey{ItemId{20}}, 4}};
    const auto total = int64_t{INT32_MAX} + 2;
    CHECK(CountItem(bag, id) == total);
    CHECK(StackDebits(bag, id, total - 1) == std::vector<Amount>{{plain, -INT32_MAX}, {named, -1}});
    const std::array balances{Holding{PlayerId{1}, total}};
    CHECK(Split(total, balances, Cost::Goods) == std::vector<Holding>{balances.front()});
}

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

TEST_CASE("Changing a bound stack releases its previous key before reusing a zero-count key",
          "[ItemChanges][req:party/the-partys:R4]")
{
    StackKey sword{ItemId{0x12eb7}};
    sword.alias = SubjectId{0x3964500000006};
    auto worn = sword;
    worn.worn = true;
    const Bag drawn{{sword, 0}, {worn, 1}};
    const Bag stowed{{sword, 1}, {worn, 0}};
    CHECK(StackChanges(drawn, stowed) == std::vector<Amount>{{worn, -1}, {sword, 1}});
    CHECK(StackChanges(stowed, drawn) == std::vector<Amount>{{sword, -1}, {worn, 1}});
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
    const Quantity approved{StackKey{ItemId{5}}, 20};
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
    LooseItem item{SubjectId{2}, StackKey{ItemId{5}}, true};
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

TEST_CASE("A wardrobe change prefers the plain garment and never equips a bound or locked twin",
          "[party-items][req:party/the-partys:R4]")
{
    const StackKey plain{ItemId{0xcee80}};
    auto tailored = plain;
    tailored.name = "Wedding clothes";
    auto held = plain;
    held.alias = SubjectId{0x3964500000006};
    auto locked = plain;
    locked.cannotWear = true;
    CHECK_FALSE(StoryClothes({{held, 1}, {locked, 1}}, plain.base));
    CHECK(StoryClothes({{tailored, 1}, {plain, 2}}, plain.base) == Quantity{plain, 2});
    CHECK(StoryClothes({{tailored, 1}}, plain.base) == Quantity{tailored, 1});
    tailored.worn = true;
    CHECK_FALSE(StoryClothes({{tailored, 1}, {plain, 2}}, plain.base));
}
