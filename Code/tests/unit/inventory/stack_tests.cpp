#include <catch2/catch.hpp>
#include <inventory/StackTypes.h>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Pickup.h>
#include <limits>
#include <party/rules/Payment.h>
#include <type_traits>
using namespace Coop;
static_assert(!std::is_convertible_v<ItemId, StackKey>);

TEST_CASE("Only a paid item is picked up while a menu is open, and only in the watched shop", "[inventory][barter]")
{
    CHECK(CanCollect(OpenBag::None, false));
    CHECK(CanCollect(OpenBag::None, true));
    CHECK(CanCollect(OpenBag::Barter, true));
    CHECK_FALSE(CanCollect(OpenBag::Barter, false));
    CHECK_FALSE(CanCollect(OpenBag::Other, true));
    CHECK_FALSE(CanCollect(OpenBag::Other, false));
}

TEST_CASE("A stale decorated list on a roll cannot restore the authored count",
          "[loot][ItemChanges][req:features/items:E14]")
{
    StackKey stolen{ItemId{0x12eb7}};
    stolen.owner = ItemId{0x13486};
    const StackCounts spent{3, 0, true};
    CHECK(spent.Total() == 0);
    CHECK(CountList(spent.Total(), 1, &stolen).count == 0);
    const StackCounts last{3, 1, true};
    const auto piece = CountList(last.Total(), 4, &stolen);
    CHECK(piece.count == 1);
    CHECK(piece.remaining == 0);
}

TEST_CASE("Unsupported lists and whole quest aliases reserve their share before any loose removal",
          "[container-transfer][ItemChanges][req:features/items:E4][req:features/items:E14]")
{
    const StackCounts carried{6, -1};
    const auto unsupported = CountList(carried.Total(), 2, nullptr);
    CHECK(unsupported.count == 0);
    CHECK(unsupported.remaining == 3);

    StackKey bound{ItemId{0x12eb7}};
    bound.quest = GENERATE(false, true);
    if (!bound.quest)
        bound.alias = SubjectId{0x3964500000006};
    const auto whole = CountList(unsupported.remaining, 2, &bound);
    CHECK(whole.count == 2);
    CHECK(whole.remaining == 1);
    const auto partial = CountList(whole.remaining, 2, &bound);
    CHECK(partial.count == 0);
    CHECK(partial.remaining == 0);
}

TEST_CASE("Physical forms have independent quantities before equal recipe keys are combined",
          "[ItemChanges][req:features/items:E14]")
{
    StackKey brew{kBrewed};
    brew.mixture = Mixture{false, {{ItemId{42}, 1.f, 0, 30, 12.f}}};
    const StackCounts gone{1, -2};
    const StackCounts fresh{0, 3};
    CHECK(CountList(gone.Total(), 1, &brew).count == 0);
    const auto listed = CountList(fresh.Total(), 1, &brew);
    CHECK(listed.count == 1);
    CHECK(listed.remaining == 2);
    CHECK(CountList(listed.remaining, -1, &brew).remaining == 2);
    CHECK(CountList(listed.remaining, 0, &brew).count == 0);
    CHECK(StackCounts{uint64_t{INT32_MAX} + 2, -3}.Total() == INT32_MAX - 1);
    CHECK(StackCounts{UINT32_MAX, INT32_MAX}.Total() == INT32_MAX);
    CHECK(StackCounts{UINT64_MAX, INT32_MIN}.Total() == INT32_MAX);
}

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
    const auto result = DecideTake(PlayerId{7}, &player, &item, tap, 0);
    CHECK(std::get<Unavailable>(result) == Unavailable{item.object, Reason::Gone});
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

TEST_CASE("Stack reports change only the affected counts and replay to the exact bag", "[ItemChanges]")
{
    const StackKey sword{ItemId{0x12eb7}};
    auto worn = sword;
    worn.worn = true;
    worn.enchantment = ItemId{0x4b21};
    worn.charge = 500.f;
    auto drained = worn;
    drained.charge = 420.f;
    auto stolen = sword;
    stolen.owner = ItemId{0x1347b};
    const StackKey gold{kGold};
    const Bag before{{gold, 10}, {sword, 2}, {worn, 1}};
    const Bag after{{gold, 7}, {sword, 2}, {stolen, 1}, {drained, 1}};

    const auto changes = StackChanges(before, after);
    REQUIRE(changes.size() == 4);
    Bag applied = before;
    for (const auto& change : changes)
    {
        CHECK(change.item != sword);
        auto& count = applied[change.item];
        count += change.delta;
        REQUIRE(count >= 0);
        if (!count)
            applied.erase(change.item);
    }
    CHECK(applied == after);
    CHECK(StackChanges(applied, after).empty());
    CHECK(StackChanges({{sword, 1}}, {{worn, 1}}) == std::vector<Amount>{{sword, -1}, {worn, 1}});
}

TEST_CASE("A sale is never a theft, and a notice that claims both is ignored", "[items][pickup][loose]")
{
    const PlayerId buyer{2};
    Taken sale{};
    sale.object = SubjectId{0xC83E7};
    sale.winner = buyer;
    sale.stack = {StackKey{ItemId{0x1ACC7}}, 1};
    sale.bought = true;
    CHECK(DecideReceipt(buyer, nullptr, sale) == Receipt::Collect);
    CHECK(DecideReceipt(PlayerId{1}, nullptr, sale) == Receipt::Remove);
    sale.theft = true;
    CHECK(DecideReceipt(buyer, nullptr, sale) == Receipt::Ignore);
}
