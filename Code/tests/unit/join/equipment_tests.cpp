#include <catch2/catch.hpp>
#include <join/rules/Equipment.h>

using namespace Coop;

namespace
{
StackKey Named()
{
    StackKey item{ItemId{0x12EB7}};
    item.name = "Heirloom";
    item.owner = ItemId{81};
    item.health = 1.4f;
    item.enchantCharge = 600;
    item.charge = 0.f;
    item.weapon = true;
    item.effects = {{ItemId{335}, 1.5f, 0, 9, 8.f}};
    item.poison = ItemId{78};
    item.poisonCount = 3;
    return item;
}
} // namespace

TEST_CASE("Arrival takes off the inherited hand and selects the exact carried list again",
          "[join][equipment][req:features/items:R2]")
{
    const auto item = Named();
    auto right = item;
    right.worn = true;
    auto left = item;
    left.wornLeft = true;
    auto other = item;
    other.charge.reset();
    const StackKey plain{item.base};
    const Bag selected{{left, 1}, {plain, 4}, {item, 2}};
    Bag current{{right, 1}, {other, 1}, {plain, 8}};
    const auto off = DecideEquipment(selected, current);
    REQUIRE(off.action == EquipmentAction::Unequip);
    CHECK(off.worn == Quantity{right, 1});

    current.erase(right);
    current[item] = 1;
    const auto on = DecideEquipment(selected, current, off.remaining);
    REQUIRE(on.action == EquipmentAction::Equip);
    CHECK(on.carried == Quantity{item, 1});
    CHECK(on.worn == Quantity{left, 1});
    current.erase(item);
    current[left] = 1;
    CHECK(DecideEquipment(selected, current, on.remaining).action == EquipmentAction::Ready);
    CHECK(DecideEquipment(selected, current).action == EquipmentAction::Ready);
}

TEST_CASE("Two hands can draw on the same kind of stack without supplying an item twice",
          "[join][equipment][req:features/items:R2]")
{
    const auto item = Named();
    auto left = item;
    left.wornLeft = true;
    auto right = item;
    right.worn = true;
    auto different = item;
    different.effects.front().duration = 4;
    Bag current{{different, 1}, {StackKey{item.base}, 2}};
    const Bag selected{{left, 1}, {right, 1}};
    const auto first = DecideEquipment(selected, current);
    REQUIRE(first.action == EquipmentAction::Supply);
    CHECK(first.carried == Quantity{item, 0});
    CHECK(first.worn == Quantity{right, 1});
    current[item] = 1;
    const auto equip = DecideEquipment(selected, current, first.remaining);
    REQUIRE(equip.action == EquipmentAction::Equip);
    current[right] = 1;
    current.erase(item);
    const auto second = DecideEquipment(selected, current, equip.remaining);
    REQUIRE(second.action == EquipmentAction::Supply);
    CHECK(second.worn == Quantity{left, 1});
    current[item] = 1;
    const auto finish = DecideEquipment(selected, current, second.remaining);
    REQUIRE(finish.action == EquipmentAction::Equip);
    current.erase(item);
    current[left] = 1;
    CHECK(DecideEquipment(selected, current, finish.remaining).action == EquipmentAction::Ready);
}

TEST_CASE("A shared quest stack changes hands without losing its binding or forcing a personal copy",
          "[join][equipment][req:party/the-partys:R4]")
{
    auto quest = Named();
    quest.quest = true;
    auto left = quest;
    left.wornLeft = true;
    auto right = quest;
    right.worn = true;
    right.cannotWear = true;
    const Bag selected{{left, 1}};
    const auto off = DecideEquipment(selected, {{right, 1}});
    REQUIRE(off.action == EquipmentAction::Unequip);
    CHECK(off.worn.item == right);
    const auto equip = DecideEquipment(selected, {{Named(), 1}, {quest, 1}}, off.remaining);
    REQUIRE(equip.action == EquipmentAction::Equip);
    CHECK(equip.carried == Quantity{quest, 1});
    CHECK(equip.worn == Quantity{left, 1});
    CHECK(DecideEquipment(selected, {{Named(), 1}}).action == EquipmentAction::Unavailable);
    CHECK(DecideEquipment(selected, {{quest, 2}}).action == EquipmentAction::Unavailable);
    CHECK(DecideEquipment({}, {{right, 1}}).action == EquipmentAction::Unavailable);
    CHECK(DecideEquipment({{quest, 1}}, {{right, 1}}).action == EquipmentAction::Unequip);
}

TEST_CASE("Only missing equipment is staged, including a short counted stack", "[join][equipment]")
{
    const StackKey arrows{ItemId{0x1397D}};
    auto worn = arrows;
    worn.worn = true;
    const Bag selected{{worn, 20}, {arrows, 5}};
    const auto off = DecideEquipment(selected, {{worn, 8}});
    REQUIRE(off.action == EquipmentAction::Unequip);
    CHECK(off.worn.count == 8);
    const auto add = DecideEquipment(selected, {{arrows, 8}}, off.remaining);
    REQUIRE(add.action == EquipmentAction::Supply);
    CHECK(add.carried == Quantity{arrows, 8});
    CHECK(add.worn.count == 20);
    const auto on = DecideEquipment(selected, {{arrows, 20}}, add.remaining);
    REQUIRE(on.action == EquipmentAction::Equip);
    CHECK(DecideEquipment(selected, {{worn, 20}}, on.remaining).action == EquipmentAction::Ready);
}

TEST_CASE("Refused or conflicting changes cannot repeat indefinitely", "[join][equipment]")
{
    auto item = Named();
    item.worn = true;
    auto other = item;
    other.name = "Other";
    const Bag selected{{item, 1}, {other, 1}};
    const auto supply = DecideEquipment(selected, {});
    REQUIRE(supply.action == EquipmentAction::Supply);
    CHECK(DecideEquipment(selected, {}, supply.remaining).action == EquipmentAction::Unavailable);
    const Bag current{{Named(), 1}, {other, 1}};
    const auto equip = DecideEquipment(selected, current);
    REQUIRE(equip.action == EquipmentAction::Equip);
    CHECK(DecideEquipment(selected, current, equip.remaining).action == EquipmentAction::Unavailable);
    auto displaced = other;
    displaced.worn = false;
    CHECK(DecideEquipment(selected, {{item, 1}, {displaced, 1}}, equip.remaining).action ==
          EquipmentAction::Unavailable);
    const auto off = DecideEquipment({}, {{item, 1}});
    REQUIRE(off.action == EquipmentAction::Unequip);
    CHECK(DecideEquipment({}, {{item, 1}}, off.remaining).action == EquipmentAction::Unavailable);
}

TEST_CASE("Arrival preserves a selected lock and refuses unrepresentable actor state", "[join][equipment]")
{
    auto locked = Named();
    locked.cannotWear = true;
    auto worn = locked;
    worn.worn = true;
    const auto equip = DecideEquipment({{worn, 1}}, {{Named(), 1}});
    REQUIRE(equip.action == EquipmentAction::Equip);
    CHECK(equip.worn.item.cannotWear);
    CHECK_FALSE(equip.carried.item.RequiresActorState());
    CHECK(DecideEquipment({{locked, 1}}, {}).action == EquipmentAction::Unavailable);
    CHECK(DecideEquipment({}, {{locked, 1}}).action == EquipmentAction::Unavailable);
    CHECK(DecideEquipment({{locked, 1}}, {{locked, 1}}).action == EquipmentAction::Ready);
    CHECK(DecideEquipment({{worn, 0}}, {}).action == EquipmentAction::Ready);
    CHECK(DecideEquipment({{worn, -1}}, {}).action == EquipmentAction::Unavailable);
    worn.wornLeft = true;
    CHECK(DecideEquipment({{worn, 1}}, {}).action == EquipmentAction::Unavailable);
}

TEST_CASE("A plain-looking alias must survive the subsequent ordinary count correction",
          "[join][equipment][req:features/items:E4]")
{
    const StackKey key{ItemId{0x9E01F}};
    const Bag bound{{key, 1}};
    const Bag current{{key, 3}};
    CHECK(DecideEquipment(bound, current, {}, bound).action == EquipmentAction::Ready);
    CHECK(DecideEquipment({}, current, {}, bound).action == EquipmentAction::Unavailable);
    auto other = key;
    other.name = "Another copy";
    CHECK(DecideEquipment({{other, 1}}, current, {}, bound).action == EquipmentAction::Unavailable);
}

TEST_CASE("A fresh read after an unequip can retire several conflicts and keep a matching piece in place",
          "[join][equipment][req:features/items:E15]")
{
    StackKey first{ItemId{10}};
    first.worn = true;
    StackKey second{ItemId{20}};
    second.wornLeft = true;
    StackKey kept{ItemId{30}};
    kept.worn = true;
    auto wanted = Named();
    wanted.worn = true;
    const Bag selected{{kept, 1}, {wanted, 1}};
    const auto takeOff = DecideEquipment(selected, {{first, 1}, {second, 1}, {kept, 1}});
    REQUIRE(takeOff.action == EquipmentAction::Unequip);
    CHECK(takeOff.worn.item == first);
    const auto next = DecideEquipment(selected, {{kept, 1}, {Named(), 1}}, takeOff.remaining);
    REQUIRE(next.action == EquipmentAction::Equip);
    CHECK(next.worn.item == wanted);
    CHECK(DecideEquipment(selected, selected, next.remaining).action == EquipmentAction::Ready);
}

TEST_CASE("A character can wear this world's quest item but cannot import a bound copy", "[join][equipment]")
{
    auto claw = Named();
    claw.quest = true;
    auto worn = claw;
    worn.wornLeft = true;
    auto foreign = claw;
    foreign.name = "Foreign";
    Bag world{{claw, 1}};
    const Bag selected{{foreign, 1}, {worn, 1}};
    CHECK(ArrivalBag(selected, world, false) == world);
    CHECK(ArrivalBag(selected, world, true) == Bag{{worn, 1}});
    CHECK(ArrivalBag(world, {{worn, 1}}, false) == world);
    world[claw] = INT32_MAX;
    world[worn] = 1;
    CHECK_FALSE(ArrivalBag(selected, world, true));
}
