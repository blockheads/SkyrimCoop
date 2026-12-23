#include <catch2/catch.hpp>
#include <core/ReferenceTypes.h>
#include <core/rules/NpcSubject.h>
#include <inventory/DropTypes.h>
#include <inventory/rules/Drops.h>
#include <limits>

using namespace Coop;

TEST_CASE("A drop pairs only with a matching observed loss from one ordinary stack",
          "[Items][drops][req:features/items:R2]")
{
    StackKey blade{ItemId{0x12eb7}};
    blade.health = 1.3f;
    blade.name = "Soot";
    auto worn = blade;
    worn.wornLeft = true;
    const Quantity stack{blade, 1};
    CHECK(MatchesDrop({worn, -1}, stack));
    CHECK_FALSE(MatchesDrop({worn, 1}, stack));
    CHECK_FALSE(MatchesDrop({worn, -1}, {blade, 2}));
    worn.health = 1.4f;
    CHECK_FALSE(MatchesDrop({worn, -1}, stack));
    worn.health = blade.health;
    worn.name.clear();
    CHECK_FALSE(MatchesDrop({worn, -1}, stack));
    worn = blade;
    worn.quest = true;
    CHECK_FALSE(MatchesDrop({worn, -1}, {worn, 1}));
}

TEST_CASE("The host needs one valid destination and a full debit for a drop", "[Items][drops]")
{
    const ActorLife body{SubjectId{33}, LifeId{4}};
    const Taker taker{body};
    Report debit{body, 2, {StackKey{ItemId{17}}, -2}, {}, DropSite{0x51}};
    REQUIRE(ApproveDrop(&taker, debit, -2));
    CHECK_FALSE(ApproveDrop(&taker, debit, -1));
    CHECK_FALSE(ApproveDrop(nullptr, debit, -2));
    debit.drop->world = 30;
    CHECK_FALSE(ApproveDrop(&taker, debit, -2));
    debit.drop->cell = 0;
    CHECK(ApproveDrop(&taker, debit, -2));
    debit.drop->position[2] = std::numeric_limits<float>::infinity();
    CHECK_FALSE(ApproveDrop(&taker, debit, -2));
    debit.drop->position[2] = 0;
    debit.trainer = body;
    CHECK_FALSE(ApproveDrop(&taker, debit, -2));
}

TEST_CASE("Only a single unprotected binding can follow its real drop in the same space",
          "[Items][drops][req:features/items:E7]")
{
    StackKey journal{ItemId{0x39654}};
    journal.alias = SubjectId{0x123400000005};
    CHECK(MatchesDrop({journal, -1}, {journal, 1}));
    CHECK_FALSE((Quantity{journal, 2}.ValidDrop()));
    auto different = journal;
    different.alias = SubjectId{0x123400000006};
    CHECK_FALSE(MatchesDrop({journal, -1}, {different, 1}));
    journal.quest = true;
    CHECK_FALSE((Quantity{journal, 1}.ValidDrop()));
    CHECK((DropSite{123}.MatchesSpace(123, 0)));
    CHECK_FALSE((DropSite{123}.MatchesSpace(124, 0)));
    CHECK_FALSE((DropSite{123}.MatchesSpace(123, 9)));
    CHECK((DropSite{0, 9}.MatchesSpace(124, 9)));
    CHECK_FALSE((DropSite{0, 9}.MatchesSpace(124, 8)));
    CHECK_FALSE((DropSite{123, 9}.MatchesSpace(123, 9)));
}

TEST_CASE("Only a live drop needs a floor record in an ordinary save",
          "[Items][drops][drop-save][req:features/session:R3][req:general/once:R4]")
{
    const auto id = DropId(ActionId{17});
    const Grip held{PlayerId{2}, ActionId{42}};
    const Pose pose{id, held.action, 6, -11, 42, 7, {0, 0, 1, 0}};
    const DropSite site{0, 60, {-44, 31, 9}, {0, 1, -0.5f}};
    LooseItem item{id, StackKey{ItemId{17}}, true, held, pose, 3};
    CHECK_FALSE(ItemForSave(item, InventoryImage::Ordinary, 0));
    CHECK(ItemForSave(item, InventoryImage::Fresh, 0) == item);

    item.drop = DropOrigin{site, held.writer, 19};
    const auto saved = ItemForSave(item, InventoryImage::Ordinary, 0);
    REQUIRE(saved);
    CHECK(saved->object == id);
    CHECK(saved->item == item.item);
    CHECK(saved->count == 3);
    CHECK(saved->drop == DropOrigin{site});
    CHECK_FALSE(saved->grip);
    CHECK(saved->pose == Pose{id, {}, 1, -11, 42, 7, {0, 0, 1, 0}});
    CHECK(ItemForSave(*saved, InventoryImage::Ordinary, 0) == saved);
    CHECK(item.grip == held);
    CHECK(item.pose == pose);

    item.present = false;
    CHECK_FALSE(ItemForSave(item, InventoryImage::Ordinary, 0));
    CHECK_FALSE(ItemForSave(item, InventoryImage::Fresh, 0));
}

TEST_CASE("A drop's form belongs only to the image that actually contains it",
          "[Items][drops][drop-save][req:features/session:R3][req:features/items:R2]")
{
    const auto id = DropId(ActionId{3});
    const Grip held{PlayerId{1}, ActionId{7}};
    const LooseItem item{id, StackKey{ItemId{21}}, true, held, {id, held.action, 4, 10, 20, 30}, 1, DropOrigin{{42}}};
    constexpr uint32_t form = 0xff003077;
    const auto loaded = ItemForSave(item, InventoryImage::Loaded, form);
    REQUIRE(loaded);
    CHECK(loaded->drop->image == 0);
    CHECK(loaded->grip == held);
    const auto captured = ItemForSave(item, InventoryImage::Fresh, form);
    REQUIRE(captured);
    CHECK(captured->drop->image == form);
    CHECK(captured->grip == held);
    CHECK(captured->pose == item.pose);
    const auto saved = ItemForSave(item, InventoryImage::Ordinary, form);
    REQUIRE(saved);
    CHECK(saved->drop->image == form);
    CHECK_FALSE(saved->grip);
    CHECK(saved->pose == Pose{id});
    // The loaded reference may still be waiting for its cell when the host saves again.
    CHECK(ItemForSave(*saved, InventoryImage::Ordinary, 0) == saved);
    CHECK(ItemForSave(*saved, InventoryImage::Fresh, 0) == saved);
}

TEST_CASE("A save-created item has one image name that no drop, placed item or actor can take",
          "[Items][drops][image][req:features/items:R2]")
{
    constexpr uint32_t spoon = 0xff000f87;
    const auto name = ImageId(spoon);
    CHECK(ImageSubject(name));
    CHECK(static_cast<uint32_t>(name) == spoon);
    CHECK(ImageId(spoon) == name);
    CHECK(ImageId(0x0001a2b3) == SubjectId{});
    CHECK_FALSE(ImageSubject(SubjectId{}));
    CHECK_FALSE(ImageSubject(SubjectId{0x0001a2b3}));
    CHECK_FALSE(ImageSubject(NpcSubject(spoon)));
    CHECK_FALSE(ImageSubject(DropId(ActionId{spoon})));
    CHECK(SessionDrop(DropId(ActionId{spoon})));
    CHECK_FALSE(SessionDrop(name));
    CHECK_FALSE(ImageSubject(DropId(ActionId{(1ULL << 55) - 1})));
    CHECK(name != DropId(ActionId{spoon}));
}

TEST_CASE("A disabled, deleted or form-reused drop retires without touching unloaded or pending drops",
          "[Items][drops][drop-save][req:features/session:R3][req:features/items:R2]")
{
    const auto first = DropId(ActionId{10});
    const auto second = DropId(ActionId{11});
    constexpr uint32_t form = 0xff000837;
    LooseItem drop{first, StackKey{ItemId{0x747fb}}, true, {}, {first}, 1, DropOrigin{{0x13487}}};

    CHECK_FALSE(DropGone(drop, false, false));
    CHECK(DropGone(drop, true, false));
    CHECK_FALSE(DropGone(drop, true, true));
    CHECK(LeavesWorld(&drop, false));
    CHECK_FALSE(LeavesWorld(&drop, true));

    CHECK(DropImage(drop, form) == form);
    CHECK(DropImage(drop, 0) == 0);
    CHECK(ReusedDropImage(first, drop, form, second, form));
    CHECK_FALSE(ReusedDropImage(first, drop, form, first, form));
    CHECK_FALSE(ReusedDropImage(first, drop, form, second, 0x000747fb));
    CHECK_FALSE(ReusedDropImage(first, drop, form, second, form + 1));

    // A drop restored from a save carries its ESS form before its cell binds locally.
    drop.drop->image = form;
    CHECK(DropImage(drop, 0) == form);
    CHECK(ReusedDropImage(first, drop, 0, second, form));

    // A consumed drop or a placed plugin item never triggers drop retirement.
    drop.present = false;
    CHECK_FALSE(DropGone(drop, true, false));
    CHECK_FALSE(LeavesWorld(&drop, false));
    CHECK(LeavesWorld(nullptr, false));
    CHECK_FALSE(LeavesWorld(nullptr, true));
    CHECK(LeavesWorld(Deletion{}, nullptr, false));
    CHECK_FALSE(LeavesWorld(Deletion{.cellUnloading = true}, nullptr, false));
    CHECK(DropImage(drop, form) == 0);
    CHECK_FALSE(ReusedDropImage(first, drop, form, second, form));

    const LooseItem placed{SubjectId{0x00012345}, StackKey{ItemId{0x747fb}}, true, {}, {SubjectId{0x00012345}}, 1};
    CHECK_FALSE(DropGone(placed, true, false));
    CHECK(DropImage(placed, form) == 0);
    CHECK_FALSE(ReusedDropImage(placed.object, placed, form, second, form));
}

TEST_CASE("DropNames evicts a dead handle when Skyrim reuses its created form number",
          "[Items][drops][req:features/items:R2]")
{
    DropNames names;
    const auto first = DropId(ActionId{1});
    const auto second = DropId(ActionId{2});
    const auto third = DropId(ActionId{3});
    constexpr NativeDrop oldRef{0xff000837, 0x10ff36};
    constexpr NativeDrop reusedSpawn{0xff000837, 0x20ff36};
    constexpr NativeDrop reusedDrop{0xff000837, 0x30ff36};

    REQUIRE(names.Bind(oldRef, first, false));
    CHECK(names.Reference(first) == oldRef);

    REQUIRE(names.Bind(reusedSpawn, second, false));
    CHECK_FALSE(names.Object(oldRef));
    CHECK_FALSE(names.Reference(first));
    CHECK(names.Object(reusedSpawn) == second);
    CHECK(names.Reference(second) == reusedSpawn);

    REQUIRE(names.Capture(reusedDrop));
    CHECK_FALSE(names.Object(reusedSpawn));
    CHECK_FALSE(names.Reference(second));
    REQUIRE(names.Bind(reusedDrop, third, true));
    CHECK(names.Object(reusedDrop) == third);
    CHECK(names.Reference(third) == reusedDrop);
}
