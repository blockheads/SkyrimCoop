#include <array>
#include <catch2/catch.hpp>
#include <inventory/rules/Alias.h>

using namespace Coop;
TEST_CASE("Only the first credit of a bound take from a holder is a find",
          "[party-items][chat][req:features/tools:R2][req:party/the-partys:R4]")
{
    StackKey book{ItemId{0x39654}};
    CHECK_FALSE(FoundHolderBinding({book, 1}, true, false));
    book.alias = SubjectId{0x3964500000010};
    CHECK(FoundHolderBinding({book, 1}, true, false));
    CHECK_FALSE(FoundHolderBinding({book, -1}, true, false));
    CHECK_FALSE(FoundHolderBinding({book, 1}, false, false));
    CHECK_FALSE(FoundHolderBinding({book, 1}, true, true));
}

TEST_CASE("Both holders, list, life and action identify an alias result", "[req:features/items:E4]")
{
    StackKey item{ItemId{0x39654}};
    item.alias = SubjectId{0x3964500000010};
    const AliasMove move{ActionId{55}, PlayerId{88}, {SubjectId{7}, LifeId{2}}, PlacedAlias(SubjectId{12}, item),
                         {SubjectId{42}, LifeId{9}}, {item, 1}};
    AliasWork pending{move, AliasOperation::Move};
    AliasObservation seen{move, AliasAccess::Observed, false, true};
    CHECK(ResolveAlias(&pending, seen) == AliasStep::Commit);
    CHECK(ResolveAlias(nullptr, seen) == AliasStep::Ignore);
    seen.move.action = ActionId{50};
    CHECK(ResolveAlias(&pending, seen) == AliasStep::Ignore);
    seen.move = move;
    seen.move.target.life = LifeId{99};
    CHECK(ResolveAlias(&pending, seen) == AliasStep::Ignore);
    seen.move = move;
    seen.move.stack.item.alias = SubjectId{0x3964500000011};
    CHECK(ResolveAlias(&pending, seen) == AliasStep::Ignore);
    seen.move = move;
    seen.atTarget = false;
    CHECK(ResolveAlias(&pending, seen) == AliasStep::Inspect);
    pending.operation = AliasOperation::Inspect;
    CHECK(ResolveAlias(&pending, seen) == AliasStep::WaitForHolders);
    seen.atSource = true;
    CHECK(ResolveAlias(&pending, seen) == AliasStep::Reject);
}

TEST_CASE("Only a quest-created fill needs to resolve a different local form on load", "[req:features/items:E4]")
{
    const SubjectId source{0x39646};
    StackKey item{ItemId{0x39654}};
    item.quest = true;
    AliasMove move{.list = PlacedAlias(source, item), .stack = {item, 1}};
    const std::array local{SubjectId{0xff012345}};
    const std::array returned{source};
    CHECK_FALSE(HoldersChanged(move, {}, local));
    CHECK(HoldersChanged(move, {}, returned));
    CHECK(HoldersChanged(move, {item.base}, {}));

    item.alias = SubjectId{0x3964500000010};
    move.stack = {item, 1};
    move.list = PlacedAlias(source, item);
    CHECK_FALSE(HoldersChanged(move, {}, local));
    move.list = PlacedAlias(item.alias, item);
    CHECK_FALSE(HoldersChanged(move, {}, {}));
    CHECK(HoldersChanged(move, {}, local));
}

TEST_CASE("A deferred pickup requires the same placed stack, finder and host life", "[req:features/items:E4]")
{
    const Taker finder{{SubjectId{7}, LifeId{2}}};
    Taker host{{SubjectId{42}, LifeId{9}}};
    LooseItem current{SubjectId{12}, StackKey{ItemId{0x39654}}, true};
    current.item.alias = SubjectId{0x3964500000010};
    const AliasMove move{ActionId{55}, PlayerId{88}, finder.body, PlacedAlias(current.object, current.item),
                         host.body, {current.item, 1}};
    CHECK(CanMove(move, &finder, &host, &current));
    CHECK_FALSE(CanMove(move, nullptr, &host, &current));
    CHECK_FALSE(CanMove(move, &finder, &host, nullptr));
    SECTION("The holder has a new life")
    {
        host.body.life = LifeId{10};
    }
    SECTION("The same list is on a different reference")
    {
        current.object = SubjectId{13};
    }
    SECTION("The list was taken")
    {
        current.present = false;
    }
    SECTION("The count changed")
    {
        ++current.count;
    }
    SECTION("The same alias changed ownership")
    {
        current.item.owner = ItemId{42};
    }
    CHECK_FALSE(CanMove(move, &finder, &host, &current));
}

TEST_CASE("Only one proven binding can be improved and its wear stays local",
          "[party-items][req:party/the-partys:R4]")
{
    StackKey before{ItemId{0x12eb7}};
    before.alias = SubjectId{0x123400000001};
    auto worn = before;
    worn.worn = true;
    auto after = before;
    after.health = 1.2f;
    const Bag held{{worn, 1}};
    InventoryView view;
    view.amounts[before] = 1;
    const auto proposed = ChangedAlias(view, before, {{after, 1}});
    REQUIRE(proposed);
    REQUIRE(proposed->after);
    const auto edit = MatchAliasEdit(held, *proposed);
    REQUIRE(edit);
    REQUIRE(edit->after);
    CHECK(edit->after->worn);
    CHECK(edit->after->health == 1.2f);
    CHECK_FALSE(MatchAliasEdit({{before, 2}}, *proposed));
    CHECK_FALSE(MatchAliasEdit({{after, 1}}, *proposed));
    CHECK_FALSE(ChangedAlias(view, before, {{worn, 1}}));
    after.alias = SubjectId{0x123400000002};
    CHECK_FALSE(ChangedAlias(view, before, {{after, 1}}));
    after.alias = before.alias;
    after.owner = ItemId{5};
    CHECK_FALSE(MatchAliasEdit(held, {before, after}));
    const StackKey plain{before.base};
    CHECK_FALSE(ChangedAlias(view, plain, {}));
    CHECK_FALSE(ChangedAlias(view, before, {{plain, 1}})); // Losing the binding can leave the item.
    view.amounts[plain] = 1;
    CHECK(ChangedAlias(view, before, {{plain, 1}}) == AliasEdit{before, {}});
    CHECK_FALSE(MatchAliasEdit(held, {before, {}}));
    CHECK_FALSE(LastAlias({{before, 1}, {StackKey{before.base}, 1}}, before.base));
    after = before;
    after.effects.push_back({ItemId{0xff001234}});
    CHECK_FALSE(ChangedAlias(view, before, {{after, 1}}));
    after.effects.front().effect = ItemId{0x1234};
    after.name = "Winter's Edge";
    CHECK(ChangedAlias(view, before, {{after, 1}}));
    after.effects.clear();
    CHECK_FALSE(ChangedAlias(view, before, {{after, 1}}));
}

TEST_CASE("Spending charge or poisoning a bound sword stays local to its wielder",
          "[party-items][req:party/the-partys:R4]")
{
    StackKey sword{ItemId{0x12eb7}};
    sword.alias = SubjectId{0x123400000001};
    sword.enchantment = ItemId{0x4605a};
    sword.enchantCharge = 1000;
    sword.charge = 1000.f;
    InventoryView view;
    view.amounts[sword] = 1;
    auto used = sword;
    SECTION("A hit spends charge")
    {
        used.charge = 300.f;
    }
    SECTION("The player applies poison")
    {
        used.poison = ItemId{0x3a5a4};
        used.poisonCount = 1;
    }
    REQUIRE(used.WellFormed());
    CHECK_FALSE(ChangedAlias(view, sword, {{used, 1}}));
    CHECK_FALSE(MatchAliasEdit({{sword, 1}}, {sword, used}));
}
