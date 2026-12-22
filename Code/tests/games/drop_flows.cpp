#include <algorithm>
#include <array>
#include <core/ReferenceTypes.h>
#include <fake/ChestGames.h>
#include <fake/FakeWorld.h>
#include <fake/SaveGames.h>
#include <game/GameInput.h>
#include <initializer_list>
#include <join/Images.h>
#include <join/PartyArchive.h>
#include <join/rules/SaveRequests.h>
#include <party/rules/Ownership.h>
#include <world/rules/Console.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr NativeDrop original{0xff002f15, 0x110421};
constexpr DropSite inn{0x13487, 0, {45, 63, 89}, {0, 0, 2}};

StackKey OldFriend()
{
    StackKey item{ItemId{0x12eb7}};
    item.enchantment = ItemId{0x4605a};
    item.enchantCharge = 1000;
    item.charge = 800.f;
    item.health = 1.4f;
    item.name = "Old Friend";
    return item;
}

StackKey Flask()
{
    StackKey flask{kBrewed};
    flask.mixture = Mixture{false, {{ItemId{0x3eb15}, 10, 0, 60, 2}}};
    flask.name = "Juniper";
    flask.owner = ItemId{17};
    return flask;
}

void Drop(Game& aGame, FakeInventory& aBag, const Quantity& aStack, DropSite aSite = inn)
{
    aBag.bag.at(aStack.item) -= aStack.count;
    const auto kept = aBag.kept.find(aStack.item.alias);
    const auto ref = aStack.item.HasBinding() && kept != aBag.kept.end() ? kept->second : original;
    aBag.loose[ref] = {aStack, aSite};
    GameInput input;
    input.playing = true;
    for (int call = 0; call < 2; ++call) // 19689 nested in 40454
        if (aBag.dropNames.Capture(ref))
            input.drops.Post(ref);
    input.changed.Post(aStack.item.base);
    input.Deliver(aGame, true);
}

NativeSave OrdinarySave(SaveGames& aGames, PartyArchive& aArchive)
{
    const auto records = aArchive.Publish(aGames.host);
    REQUIRE(records);
    const auto bytes = WriteParty({SaveMode::Host, static_cast<uint64_t>(aGames.host.World()), records,
                                   aArchive.TakeSamples()});
    REQUIRE(bytes);
    const auto point = ReadRecords(*bytes);
    REQUIRE(point);
    REQUIRE(aGames.writer.Save(point->key, *bytes));
    return aGames.writer.saved;
}
} // namespace

TEST_CASE("A partial drop has one twin per game and only the first pickup returns it",
          "[items][drops][loose][potions][req:features/items:R2]")
{
    const bool atHost = GENERATE(true, false);
    const Quantity stack{Flask(), 2};
    const Bag held{{stack.item, 3}, {plainMug, 1}};
    Party p(atHost ? held : Bag{}, atHost ? Bag{} : held);
    auto& owner = atHost ? p.home : p.away;
    auto& other = atHost ? p.away : p.home;
    owner.reader = true;
    Drop(atHost ? p.host : p.guest, owner, stack);
    p.Settle();
    CHECK(other.created == 0);
    owner.reader = false;
    p.Settle();
    REQUIRE(owner.twins.size() == 1);
    const auto id = owner.twins.begin()->first;
    CHECK(owner.twins.at(id) == original);
    CHECK(owner.created == 0);
    REQUIRE(other.created == 1);
    CHECK(other.stacks.at(id) == stack);
    CHECK(other.loose.at(other.twins.at(id)).site == inn);
    CHECK(p.authority.CountStack(atHost ? ana : ben, stack.item) == 1);
    CHECK(owner.bag.at(plainMug) == 1);
    p.Settle();
    CHECK(owner.bag.at(stack.item) == 1);
    CHECK(p.authority.CountStack(ana, stack.item) + p.authority.CountStack(ben, stack.item) == 1);
    CHECK(other.created == 1);

    p.guest.Items().PickUp(id);
    p.Receive();
    p.host.Items().PickUp(id);
    p.Settle();
    CHECK(p.home.pickups.empty());
    CHECK(p.away.pickups == std::vector{stack});
    CHECK_FALSE(owner.objects.at(id));
    CHECK_FALSE(other.objects.at(id));
    CHECK(p.authority.CountStack(ana, stack.item) + p.authority.CountStack(ben, stack.item) == 3);
}

TEST_CASE("A guest's drop waits for a loaded cell and cannot reappear after pickup",
          "[drops][loose][req:general/once:R1]")
{
    const auto heirloom = OldFriend();
    Party p({}, {{heirloom, 1}});
    p.home.attached = false;
    Drop(p.guest, p.away, {heirloom, 1});
    p.Settle();
    CHECK(p.home.created == 0);
    REQUIRE(p.away.twins.size() == 1);
    const auto id = p.away.twins.begin()->first;
    SECTION("The guest takes it before the host arrives")
    {
        p.guest.Items().PickUp(id);
        p.Settle();
        p.home.attached = true;
        p.Settle();
        CHECK(p.home.created == 0);
        CHECK(p.away.bag.at(heirloom) == 1);
    }
    SECTION("The host arrives first")
    {
        p.home.attached = true;
        p.Settle();
        REQUIRE(p.home.created == 1);
        p.host.Items().PickUp(id);
        p.Settle();
        CHECK(p.home.bag.at(heirloom) == 1);
        CHECK_FALSE(p.away.objects.at(id));
    }
}

TEST_CASE_METHOD(SaveGames, "A guest's drop survives an ordinary save before the host visits its cell",
                 "[drops][drop-save][load][req:features/session:R3][req:general/once:R4][req:features/items:R2]")
{
    const Quantity stack{OldFriend(), 1};
    constexpr DropSite outside{0, 0x3c, {-8224, 4150, 88}, {0.25f, 0, -1}};
    brought.bag[stack.item] = 1;
    Arrive();
    PartyArchive archive;
    REQUIRE(archive.Publish(host));
    homeBag.attached = false;
    Drop(guest, awayBag, stack, outside);
    Frame(8);
    REQUIRE(awayBag.twins.size() == 1);
    const auto id = awayBag.twins.begin()->first;
    REQUIRE(host.HostItems()->CountStack(ben, stack.item) == 0);
    REQUIRE(homeBag.loose.empty());
    const auto saved = OrdinarySave(*this, archive);

    // The guest loads the host's ESS. Its original reference belongs to the previous world.
    const bool attachDuringLoad = GENERATE(true, false);
    homeBag.attached = attachDuringLoad;
    awayBag.ForgetDrops();
    awayBag.loose.clear();
    Resume(rewindWorld, saved);
    Frame(24);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(reader.loaded.game == saved.game);
    CHECK(awayBag.CountStack(stack.item) == 0);
    CHECK(homeBag.loose.size() == (attachDuringLoad ? 1u : 0u));
    CHECK(awayBag.created == 1);
    REQUIRE(awayBag.twins.contains(id));
    CHECK(awayBag.loose.at(awayBag.twins.at(id)).site == outside);
    CHECK(awayBag.stacks.at(id) == stack);

    const auto before = archive.Publish(host);
    REQUIRE(before);
    homeBag.attached = true;
    Frame(4);
    REQUIRE(homeBag.created == 1);
    CHECK(homeBag.loose.at(homeBag.twins.at(id)).site == outside);
    const auto after = archive.Publish(host);
    REQUIRE(after);
    CHECK((before == after) == attachDuringLoad);
    const auto bound = archive.Open();
    REQUIRE(bound);
    REQUIRE(bound->inventory.objects.size() == 1);
    const auto& item = bound->inventory.objects.front();
    REQUIRE(item.drop);
    CHECK(item.drop->image == homeBag.twins.at(id).form);
    const auto fresh = ReadRecords(SaveNow());
    REQUIRE(fresh);
    CHECK(std::ranges::find(fresh->inventory.objects, item) != fresh->inventory.objects.end());
    REQUIRE(host.Items().PickUp(id));
    Frame(8);
    CHECK(homeBag.pickups == std::vector{stack});
    CHECK(awayBag.pickups.empty());
    CHECK(homeBag.loose.empty());
    CHECK(awayBag.loose.empty());
    CHECK(host.HostItems()->CountStack(ana, stack.item) == 1);
    CHECK(host.HostItems()->CountStack(ben, stack.item) == 0);
    const auto taken = ReadRecords(OrdinarySave(*this, archive));
    REQUIRE(taken);
    CHECK(taken->inventory.objects.empty());
}

TEST_CASE_METHOD(SaveGames, "An unplaced drop keeps the guest's last offset without restoring the grip",
                 "[drops][drop-save][load][req:features/physics:R1][req:general/once:R4][req:features/session:R3]")
{
    const Quantity stack{OldFriend(), 1};
    brought.bag[stack.item] = 1;
    Arrive();
    homeBag.attached = false;
    Drop(guest, awayBag, stack);
    Frame(8);
    REQUIRE(awayBag.twins.size() == 1);
    const auto id = awayBag.twins.begin()->first;
    PartyArchive archive;
    const auto before = archive.Publish(host);
    REQUIRE(before);
    const auto balances = host.ScriptInput()->View()->balances;
    REQUIRE(balances);
    awayBag.positions[id] = {id, {}, 0, 35, 80, 140, {0, 0, 1, 0}};
    REQUIRE(awayBag.TryGrab(id));
    Frame(10);
    REQUIRE(host.HostItems()->Object(id));
    REQUIRE(host.HostItems()->Object(id)->grip);
    const auto moving = archive.Publish(host);
    REQUIRE(moving);
    const SaveAccess pinned{SaveMode::Host, static_cast<uint64_t>(host.World()), moving, archive.TakeSamples()};

    // Only the hand moves between publications. A delayed save still sees its own sample.
    awayBag.positions.at(id).x = 72;
    Frame(6);
    REQUIRE(host.HostItems()->Object(id)->pose.x == 72);
    const auto saved = OrdinarySave(*this, archive);
    CHECK(moving == before);
    CHECK(archive.Current() == moving);
    CHECK(host.ScriptInput()->View()->balances == balances);
    const auto bytes = WriteParty(pinned);
    REQUIRE(bytes);
    const auto earlier = ReadRecords(*bytes);
    REQUIRE(earlier);
    REQUIRE(earlier->inventory.objects.size() == 1);
    CHECK(earlier->inventory.objects.front().pose == Pose{id, {}, 1, 35, 80, 140, {0, 0, 1, 0}});
    REQUIRE(archive.Publish(host, true));
    const auto solo = archive.Open();
    REQUIRE(solo);
    REQUIRE(solo->inventory.objects.size() == 1);
    const auto& floor = solo->inventory.objects.front();
    CHECK_FALSE(floor.grip);
    CHECK(floor.pose == Pose{id, {}, 1, 72, 80, 140, {0, 0, 1, 0}});

    // Release commits the last position to the cached floor, even without another hand sample.
    awayBag.held.reset();
    Frame(6);
    REQUIRE_FALSE(host.HostItems()->Object(id)->grip);
    const auto released = archive.Publish(host);
    REQUIRE(released);
    CHECK(released != moving);
    const auto atRest = archive.Open();
    REQUIRE(atRest);
    CHECK(atRest->inventory == solo->inventory);
    Frame(2);
    CHECK(archive.Publish(host) == released);
    CHECK(host.ScriptInput()->View()->balances == balances);

    awayBag.ForgetDrops();
    awayBag.loose.clear();
    Resume(rewindWorld, saved);
    Frame(24);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK_FALSE(awayBag.held);
    CHECK_FALSE(awayBag.supported.contains(id));
    CHECK(awayBag.positions.at(id) == floor.pose);
    REQUIRE(guest.Items().PickUp(id));
    Frame(8);
    REQUIRE(awayBag.pickups == std::vector{stack});
    const auto taken = OrdinarySave(*this, archive);
    homeBag.attached = true;
    awayBag.ForgetDrops();
    Resume(nextWorld, taken);
    Frame(24);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    CHECK(homeBag.created == 0);
    CHECK(awayBag.created == 1);
    CHECK(awayBag.CountStack(stack.item) == 1);
    CHECK(awayBag.pickups == std::vector{stack});
    CHECK(awayBag.loose.empty());
    CHECK_FALSE(host.HostItems()->Object(id));
}

TEST_CASE_METHOD(SaveGames, "A placed drop whose cell unloads on the host stays in its save",
                 "[drops][drop-save][req:features/session:R3][req:features/items:R2]")
{
    const Quantity stack{Flask(), 2};
    brought.bag[stack.item] = 3;
    Arrive();
    Drop(guest, awayBag, stack);
    Frame(8);
    REQUIRE(homeBag.twins.size() == 1);
    const auto [id, ref] = *homeBag.twins.begin();
    homeBag.objects.erase(id);
    homeBag.stacks.erase(id);
    Frame(8);
    PartyArchive archive;
    const auto records = ReadRecords(OrdinarySave(*this, archive));
    REQUIRE(records);
    REQUIRE(records->inventory.objects.size() == 1);
    const auto& item = records->inventory.objects.front();
    CHECK(item.object == id);
    CHECK(item.present);
    REQUIRE(item.drop);
    CHECK(item.drop->image == ref.form);
}

TEST_CASE_METHOD(SaveGames, "An ordinary load reuses the same dropped stack on both games",
                 "[drops][drop-save][load][req:features/session:R3][req:general/once:R1][req:features/items:R2]")
{
    const Quantity stack{Flask(), 2};
    brought.bag[stack.item] = 3;
    Arrive();
    Drop(guest, awayBag, stack);
    Frame(8);
    REQUIRE(homeBag.twins.size() == 1);
    const auto [id, ref] = *homeBag.twins.begin();
    PartyArchive archive;
    const auto saved = OrdinarySave(*this, archive);
    const auto records = ReadRecords(saved);
    REQUIRE(records);
    REQUIRE(records->inventory.objects.size() == 1);
    const auto& item = records->inventory.objects.front();
    CHECK(item.object == id);
    REQUIRE(item.drop);
    CHECK(item.drop->image == ref.form);

    // Each load assigns a fresh handle to the same FF form in the host file.
    const NativeDrop here{ref.form, 3344}, there{ref.form, 5566};
    homeBag.ForgetDrops();
    awayBag.ForgetDrops();
    homeBag.loose = {{here, {stack, inn}}};
    awayBag.loose.clear();
    Resume(rewindWorld, saved);
    SECTION("The host takes the loaded reference before the guest's capture")
    {
        // Hold the capture while the host's drop binds to the loaded form.
        homeBag.reader = true;
        host.Items().StackChanged(mug);
        Frame(4);
        REQUIRE(homeBag.twins.at(id) == here);
        homeBag.reader = false;
        host.Items().ReadersFinished();
        const auto before = writer.saves;
        writer.onSave = [&] { host.Files({writer.key, writer.saved}); };
        REQUIRE(host.Items().PickUp(id));
        Frame(24);
        REQUIRE(guest.Entry().phase == EntryPhase::Ready);
        CHECK(writer.saves == before + 1);
        CHECK(homeBag.pickups == std::vector{stack});
        CHECK(homeBag.CountStack(stack.item) == 2);
        CHECK(awayBag.CountStack(stack.item) == 1);
        CHECK_FALSE(awayBag.objects.at(id));
        CHECK(awayBag.twins.empty());
        CHECK(awayBag.created == 0);
    }
    SECTION("The guest takes the loaded reference")
    {
        // The host may know the persistent form number before Skyrim can resolve it.
        homeBag.loose.clear();
        awayBag.loose = {{there, {stack, inn}}};
        Frame(24);
        REQUIRE(guest.Entry().phase == EntryPhase::Ready);
        CHECK(homeBag.twins.empty());
        CHECK(awayBag.twins.at(id) == there);
        CHECK(awayBag.CountStack(stack.item) == 1);
        const auto pending = archive.Publish(host);
        REQUIRE(pending);
        const auto waiting = archive.Open();
        REQUIRE(waiting);
        CHECK(waiting->inventory == records->inventory);
        REQUIRE(guest.Items().PickUp(id));
        Frame(4);
        CHECK(awayBag.pickups.empty());
        CHECK(awayBag.CountStack(stack.item) == 1);
        homeBag.loose[here] = {stack, inn};
        Frame(3);
        CHECK(archive.Publish(host) == pending);
        CHECK(homeBag.created == 1);
        CHECK(awayBag.created == 0);
        CHECK(homeBag.twins.at(id) == here);
        REQUIRE(guest.Items().PickUp(id));
        Frame(8);
        CHECK(awayBag.pickups == std::vector{stack});
        CHECK(homeBag.pickups.empty());
        CHECK(awayBag.CountStack(stack.item) == 3);
        CHECK(homeBag.CountStack(stack.item) == 0);
        CHECK(homeBag.loose.empty());
        CHECK(awayBag.loose.empty());
    }
}

TEST_CASE("A host unable to make a guest's drop leaves the original available locally",
          "[drops][loose][req:general/once:R1]")
{
    const auto heirloom = OldFriend();
    Party p({}, {{heirloom, 1}});
    p.home.cannotMake = true;
    Drop(p.guest, p.away, {heirloom, 1});
    p.Settle();
    CHECK(p.home.created == 0);
    CHECK(p.away.twins.empty());
    REQUIRE(p.away.loose.contains(original));
    CHECK(p.away.loose.at(original).stack == Quantity{heirloom, 1});
    CHECK(p.away.releasedDrops == 1);
    // Local 40533 is free to pick this private reference up. The bag event reports the gain.
    p.away.loose.erase(original);
    p.away.bag.at(heirloom)++;
    p.guest.Items().StackChanged(heirloom.base);
    p.Settle();
    CHECK(p.authority.CountStack(ben, heirloom) == 1);
}

TEST_CASE("A drop crossing a party charge cannot mint an item on the floor", "[drops][loose][req:general/once:R1]")
{
    Party p({}, {{plainMug, 3}});
    p.authority.Charge(ben, mug, 2, {Operation::Personal});
    Drop(p.guest, p.away, {plainMug, 2});
    p.Settle();
    CHECK(p.home.created == 0);
    CHECK_FALSE(p.away.loose.contains(original));
    CHECK(p.authority.CountStack(ben, plainMug) == 1);
    CHECK(p.away.bag.at(plainMug) == 1);
}

TEST_CASE_METHOD(SaveGames, "The guest adopts a dropped reference already in the host image",
                 "[drops][loose][save-sync][req:features/items:R2]")
{
    const Quantity stack{Flask(), 1};
    homeBag.bag[stack.item] = 1;
    host.Items().Applied({stack.item, 1});
    Frame(3);
    Drop(host, homeBag, stack);
    Frame(6);
    REQUIRE(homeBag.twins.size() == 1);
    const auto id = homeBag.twins.begin()->first;
    const auto records = ReadRecords(SaveNow());
    REQUIRE(records);
    const auto& items = records->inventory.objects;
    const auto found = std::ranges::find(items, id, &LooseItem::object);
    REQUIRE(found != items.end());
    REQUIRE(found->drop);
    CHECK(found->drop->image == original.form);
    // The ESS carries the form number. Its handle belongs to the new process.
    const NativeDrop loaded{original.form, 5566};
    awayBag.loose[loaded] = {stack, inn};
    Arrive();
    Frame(4);
    CHECK(awayBag.created == 0);
    REQUIRE(awayBag.twins.at(id) == loaded);
    guest.Items().PickUp(id);
    Frame(6);
    CHECK(awayBag.pickups == std::vector{stack});
    CHECK_FALSE(homeBag.objects.at(id));
}

TEST_CASE_METHOD(SaveGames, "A loose item the save made is one item on both games after a party load",
                 "[drops][loose][load][image][req:features/items:R2]")
{
    // A spoon the save already held (no party drop row): each game loads the same FF number, its own handle.
    const Quantity spoon{StackKey{ItemId{0x33765}}, 1};
    Arrive();
    PartyArchive archive;
    const auto saved = OrdinarySave(*this, archive);
    const auto records = ReadRecords(saved);
    REQUIRE(records);
    REQUIRE(records->inventory.objects.empty());
    const NativeDrop here{0xff000f87, 3344}, there{0xff000f87, 5566};
    homeBag.loose = {{here, {spoon, inn}}};
    awayBag.loose = {{there, {spoon, inn}}};
    Resume(rewindWorld, saved);
    Frame(24);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    const auto name = ImageId(here.form);
    REQUIRE(homeBag.twins.at(name) == here);
    REQUIRE(awayBag.twins.at(name) == there);
    SECTION("The guest picks it up and it leaves the host's floor")
    {
        REQUIRE(guest.Items().PickUp(name));
        Frame(8);
        CHECK(awayBag.pickups == std::vector{spoon});
        CHECK(homeBag.pickups.empty());
        CHECK(awayBag.CountStack(spoon.item) == 1);
        CHECK(homeBag.loose.empty());
        CHECK(awayBag.loose.empty());
    }
    SECTION("The host picks it up and it leaves the guest's floor")
    {
        REQUIRE(host.Items().PickUp(name));
        Frame(8);
        CHECK(homeBag.pickups == std::vector{spoon});
        CHECK(awayBag.pickups.empty());
        CHECK(homeBag.loose.empty());
        CHECK(awayBag.loose.empty());
    }
    SECTION("A name only the guest holds is refused and the item stays")
    {
        // A game that joined later loaded a newer image: the host never named this one.
        const NativeDrop later{0xff000f99, 7788};
        awayBag.loose[later] = {spoon, inn};
        awayBag.twins[ImageId(later.form)] = later;
        awayBag.objects[ImageId(later.form)] = true;
        awayBag.stacks[ImageId(later.form)] = spoon;
        guest.Items().PickUp(ImageId(later.form));
        Frame(8);
        CHECK(awayBag.pickups.empty());
        CHECK(awayBag.loose.contains(later));
        CHECK(awayBag.CountStack(spoon.item) == 0);
    }
}

TEST_CASE_METHOD(Party, "A story sword belongs to each recipient and the guest can drop just its own",
                 "[party-items][drops][req:party/the-partys:R4]")
{
    const StackKey sword{ItemId{0x12eb7}};
    REQUIRE(host.Grant({sword.base, 1}));
    Settle();
    REQUIRE(away.bag.at(sword) == 1);
    CHECK(home.bag.at(sword) == 1);
    CHECK(home.marked.empty());
    CHECK(away.marked.empty());
    Drop(guest, away, {sword, 1});
    Settle();
    CHECK(authority.CountStack(ana, sword) == 1);
    CHECK(authority.CountStack(ben, sword) == 0);
    REQUIRE(home.twins.size() == 1);
    CHECK(home.stacks.at(home.twins.begin()->first) == Quantity{sword, 1});
}

TEST_CASE_METHOD(Party, "The finder never loses the original key during sharing or duplicates it on recovery",
                 "[party-items][drops][req:party/the-partys:R4]")
{
    const StackKey key{ItemId{0x93b08}};
    home.keys.insert(key.base);
    home.objects[plate] = away.objects[plate] = true;
    home.stacks[plate] = away.stacks[plate] = {key, 1};
    REQUIRE(guest.Items().PickUp(plate));
    for (int frame = 0; frame < 16; ++frame)
    {
        Step();
        if (!away.pickups.empty())
            CHECK(away.bag.at(key) == 1);
    }
    REQUIRE(away.pickups == std::vector{Quantity{key, 1}});
    REQUIRE(home.bag.at(key) == 1);
    CHECK(away.adjustments == 0);
    Drop(guest, away, {key, 1});
    Settle();
    CHECK(home.bag.at(key) == 1);
    CHECK(away.bag.at(key) == 0);
    REQUIRE(away.twins.size() == 1);
    REQUIRE(guest.Items().PickUp(away.twins.begin()->first));
    for (int frame = 0; frame < 20; ++frame)
        Step();
    CHECK(home.bag.at(key) == 1);
    CHECK(away.bag.at(key) == 1);
    CHECK(authority.CountStack(ben, key) == 1);
    CHECK(authority.CountStack(ana, key) == 1);
}

TEST_CASE_METHOD(Party, "A temporary removal-event alias leaves a dropped sword personal to whoever recovers it",
                 "[party-items][drops][req:party/the-partys:R4][req:features/items:E6]")
{
    const std::array aliases{AliasFact{0x1234, 2, 3, 8, false}};
    StackKey sword{ItemId{0x12eb7}};
    sword.alias = SelectAlias(aliases);
    REQUIRE_FALSE(sword.HasBinding());
    away.bag[sword] = 1;
    guest.Items().StackChanged(sword.base);
    Settle();
    Drop(guest, away, {sword, 1});
    Settle();
    REQUIRE(away.twins.size() == 1);
    const bool local = GENERATE(true, false);
    REQUIRE((local ? host : guest).Items().PickUp(away.twins.begin()->first));
    Settle();
    CHECK(authority.CountStack(ana, sword) == (local ? 1 : 0));
    CHECK(authority.CountStack(ben, sword) == (local ? 0 : 1));
    CHECK(home.marked.empty());
    CHECK(away.marked.empty());
}

TEST_CASE_METHOD(ChestGames, "Arvel's journal goes to the floor and back with the original alias",
                 "[container-transfer][party-items][drops][req:features/items:E7][req:party/the-partys:R4]")
{
    StackKey journal{ItemId{0x39654}};
    journal.alias = SubjectId{0x123400000005};
    const Quantity book{journal, 1};
    PutList(journal);
    OpenChest();
    guest.Holders().Use({there, HolderMove{HolderActions::Take, book}});
    Settle();
    guest.Holders().Use({});
    host.Holders().Use({});
    Settle();
    REQUIRE(home.aliasEvents == 1);
    REQUIRE(away.aliasEvents == 1);
    REQUIRE(authority.CountStack(ana, journal) == 1);
    REQUIRE(authority.CountStack(ben, journal) == 1);
    home.marked.clear();
    away.marked.clear();

    SECTION("The host and the guest can each put the same original down")
    {
        const bool atHost = GENERATE(false, true);
        auto& owner = atHost ? home : away;
        auto& other = atHost ? away : home;
        other.reader = true;
        Drop(atHost ? host : guest, owner, book);
        Settle();
        CHECK(other.boundDrops == 0);
        if (!atHost)
            CHECK_FALSE(host.SavePoint());
        other.reader = false;
        Settle();
        Settle();
        REQUIRE(owner.twins.size() == 1);
        const auto id = owner.twins.begin()->first;
        CHECK(owner.twins.at(id) == original);
        CHECK(other.boundDrops == 1);
        CHECK(home.created + away.created == 0);
        CHECK(home.stacks.at(id) == book);
        CHECK(away.stacks.at(id) == book);
        CHECK(authority.CountStack(ana, journal) == 0);
        CHECK(authority.CountStack(ben, journal) == 0);
        REQUIRE(host.SavePoint());
        PartyArchive archive;
        REQUIRE(archive.Publish(host));
        const auto before = archive.Open();
        REQUIRE(before);
        REQUIRE(before->inventory.objects.size() == 1);
        const auto& bound = before->inventory.objects.front();
        REQUIRE(bound.drop);
        CHECK(bound.drop->image == home.twins.at(id).form);
        CHECK(bound.item == journal);
        REQUIRE(guest.Items().PickUp(id));
        Settle();
        Settle();
        CHECK(home.pickups == std::vector{book});
        CHECK(away.pickups == std::vector{book});
        CHECK(home.marked.contains(journal));
        CHECK(away.marked.contains(journal));
        CHECK_FALSE(home.objects.at(id));
        CHECK_FALSE(away.objects.at(id));
        CHECK(host.SavePoint());
        REQUIRE(archive.Publish(host));
        const auto after = archive.Open();
        REQUIRE(after);
        CHECK(after->inventory.objects.empty());
    }
    SECTION("Crossed drops bind the same floor list even when the guest's bag read was delayed")
    {
        const bool delayed = GENERATE(false, true);
        away.reader = delayed;
        const bool apart = GENERATE(false, true);
        auto site = inn;
        if (apart)
            site.position[0] += 42;
        Drop(host, home, book);
        Drop(guest, away, book, site);
        Settle();
        away.reader = false;
        Settle();
        Settle();
        REQUIRE(home.twins.size() == 1);
        const auto id = home.twins.begin()->first;
        REQUIRE(away.twins.size() == 1);
        CHECK(home.twins.at(id) == original);
        CHECK(away.loose.at(away.twins.at(id)).site == inn);
        CHECK((away.twins.at(id) == original) == !apart);
        CHECK(away.reclaimedDrops == (apart ? 1 : 0));
        CHECK(away.boundDrops == (apart ? 1 : 0));
        CHECK(home.boundDrops == 0);
        CHECK(authority.CountStack(ana, journal) == 0);
        CHECK(authority.CountStack(ben, journal) == 0);
        REQUIRE(guest.Items().PickUp(id));
        Settle();
        Settle();
        CHECK(home.pickups == std::vector{book});
        CHECK(away.pickups == std::vector{book});
    }
    SECTION("A different interior refuses the guest drop and returns that list once")
    {
        home.sameDropSpace = false;
        Drop(guest, away, book);
        Settle();
        Settle();
        CHECK(home.boundDrops == 0);
        CHECK(home.twins.empty());
        CHECK(away.twins.empty());
        CHECK(away.reclaimedDrops == 1);
        CHECK(away.marked.contains(journal));
    }
    CHECK(home.loose.empty());
    CHECK(away.loose.empty());
    CHECK(home.bag.at(journal) == 1);
    CHECK(away.bag.at(journal) == 1);
    CHECK(authority.CountStack(ana, journal) == 1);
    CHECK(authority.CountStack(ben, journal) == 1);
}

TEST_CASE_METHOD(ChestGames, "A quest item found again and dropped again lies on both games each time",
                 "[party-items][drops][req:features/items:E4][req:party/the-partys:R4][req:general/same-on-every-game:R1]")
{
    StackKey bucket{ItemId{0x747fb}};
    bucket.alias = SubjectId{0x123400000005};
    const Quantity one{bucket, 1};
    home.aliasKeeps = true; // The host's quest holds the reference (the bucket, 2026-12-20).
    PutList(bucket);
    OpenChest();
    guest.Holders().Use({there, HolderMove{HolderActions::Take, one}});
    Settle();
    guest.Holders().Use({});
    host.Holders().Use({});
    Settle();
    const bool hostFirst = GENERATE(false, true), hostNext = GENERATE(false, true);
    for (const bool atHost : {hostFirst, hostNext, !hostNext})
    {
        CAPTURE(hostFirst, hostNext, atHost);
        REQUIRE(authority.CountStack(ana, bucket) == 1);
        REQUIRE(authority.CountStack(ben, bucket) == 1);
        Drop(atHost ? host : guest, atHost ? home : away, one);
        Settle();
        Settle();
        CHECK(authority.CountStack(ana, bucket) == 0);
        CHECK(authority.CountStack(ben, bucket) == 0);
        REQUIRE(home.loose.size() == 1);
        REQUIRE(away.loose.size() == 1);
        const auto id = std::ranges::find_if(home.twins, [&](const auto& aRow) { return home.objects.at(aRow.first); });
        REQUIRE(id != home.twins.end());
        REQUIRE(away.objects.at(id->first));
        REQUIRE((atHost ? host : guest).Items().PickUp(id->first));
        Settle();
        Settle();
        CHECK(home.loose.empty());
        CHECK(away.loose.empty());
    }
    CHECK(home.reclaimedDrops + away.reclaimedDrops == 0);
}

TEST_CASE("The party can pass Old Friend through a real drop in either direction",
          "[items][drops][loose][req:features/items:R2][req:general/own-game-first:R4]"
          "[req:general/same-on-every-game:R1]")
{
    const Quantity heirloom{OldFriend(), 1};
    const bool atHost = GENERATE(true, false);
    const Bag held{{heirloom.item, 1}};
    Party p(atHost ? held : Bag{}, atHost ? Bag{} : held);
    FakeInventory other;
    Game visitor(world, cy, ana, third, {.inventory = other});
    REQUIRE(p.host.Join(cy, {third}));
    const auto settle = [&] {
        for (int n = 0; n < 10; ++n)
        {
            p.Receive();
            for (auto& packet : visitor.Outgoing())
                p.host.Bind(cy).Receive(std::move(packet.bytes));
            p.host.UpdateAt(0);
            for (auto& packet : p.host.Outgoing())
                (packet.destination == cy ? visitor : p.guest).Bind(ana).Receive(std::move(packet.bytes));
            p.guest.UpdateAt(0);
            visitor.UpdateAt(0);
            for (auto* game : std::initializer_list<Game*>{&p.host, &p.guest, &visitor})
                game->BetweenFrames();
        }
    };
    settle();
    auto& owner = atHost ? p.home : p.away;
    Drop(atHost ? p.host : p.guest, owner, heirloom);
    settle();
    REQUIRE(owner.twins.size() == 1);
    const auto id = owner.twins.begin()->first;
    CHECK(owner.twins.at(id) == original);
    CHECK(owner.created == 0);
    for (auto* bag : {&p.home, &p.away, &other})
    {
        REQUIRE(bag->loose.size() == 1);
        CHECK(bag->loose.at(bag->twins.at(id)).stack == heirloom);
        CHECK(bag->CountStack(heirloom.item) == 0);
    }

    const auto& winner = atHost ? p.away : p.home;
    REQUIRE((atHost ? p.guest : p.host).Items().PickUp(id));
    CHECK(winner.loose.size() == 1);
    CHECK(winner.pickups.empty());
    if (atHost)
        REQUIRE(visitor.Items().PickUp(id));
    settle();
    CHECK(winner.pickups == std::vector{heirloom});
    CHECK(winner.bag == held);
    CHECK(other.pickups.empty());
    CHECK(owner.pickups.empty());
    CHECK(p.authority.CountStack(atHost ? ben : ana, heirloom.item) == 1);
    CHECK(p.authority.CountStack(atHost ? ana : ben, heirloom.item) == 0);
    CHECK(p.authority.CountStack(cy, heirloom.item) == 0);
    for (const auto* bag : {&p.home, &p.away, &other})
        CHECK(bag->loose.empty());
}

TEST_CASE("A guest drops one brewed dose and the host picks up its exact recipe",
          "[items][potions][drops][loose][req:features/items:R2]")
{
    StackKey fortify{kBrewed};
    fortify.mixture = Mixture{false, {{ItemId{0x3eaf3}, 25, 0, 60, 30}}};
    const Quantity dose{fortify, 1};
    Party p({}, {{fortify, 1}});
    Drop(p.guest, p.away, dose);
    p.Settle();
    REQUIRE(p.home.twins.size() == 1);
    const auto id = p.home.twins.begin()->first;
    REQUIRE(p.home.stacks.at(id) == dose);
    REQUIRE(p.host.Items().PickUp(id));
    p.Settle();
    CHECK(p.home.pickups == std::vector{dose});
    CHECK(p.home.bag == Bag{{fortify, 1}});
    CHECK(p.authority.CountStack(ana, fortify) == 1);
    CHECK(p.authority.CountStack(ben, fortify) == 0);
    CHECK(p.home.loose.empty());
    CHECK(p.away.loose.empty());
}

TEST_CASE("Console deletion of a released bucket keeps the host's save gate and published records open",
          "[drops][drop-save][console][req:features/session:R3][req:features/items:R2]")
{
    constexpr uint32_t bucket = 0x747fb;
    constexpr SubjectId stolenCup{0x00064b3d};
    const StackKey stolenItem{ItemId{0x64b3d}};
    const bool hostHolds = GENERATE(false, true);
    const bool collected = GENERATE(false, true);
    CAPTURE(hostHolds, collected);

    FakeWorld homeWorld, awayWorld;
    homeWorld.sites[first.actor] = inn;
    homeWorld.items.insert(bucket);
    SaveGames games({.objects = &homeWorld}, {.objects = &awayWorld});
    games.Arrive();
    PartyArchive archive;
    REQUIRE(archive.Publish(games.host));

    const auto place = ConsoleEdit("PlaceAtMe", "player.placeatme 747FB 1", 0x14);
    REQUIRE(place);

    const auto runRound = [&](bool deleteGuestTwin) {
        std::set<SubjectId> before;
        for (const auto& [id, _] : games.homeBag.twins)
            before.insert(id);
        REQUIRE(games.host.Objects().Inputs()->Console(*place, false));
        games.Frame(6);
        SubjectId id{};
        for (const auto& [candidate, _] : games.homeBag.twins)
            if (!before.contains(candidate))
                id = candidate;
        REQUIRE(id != SubjectId{});
        REQUIRE(games.awayBag.twins.contains(id));

        auto& holderBag = hostHolds ? games.homeBag : games.awayBag;
        holderBag.positions[id] = Pose{id, {}, 0, 10, 20, 30};
        REQUIRE(holderBag.TryGrab(id));
        games.Frame(3);
        holderBag.positions[id] = Pose{id, {}, 0, 15, 25, 35};
        games.Frame(2);
        // Release the bucket, then console-delete while it settles (~1 frame later, before tail/rest finishes).
        holderBag.held.reset();
        games.Frame(1);
        games.homeBag.DeleteDrop(id, collected);
        if (deleteGuestTwin)
            games.awayBag.DeleteDrop(id, collected);
        games.Frame(4);
        return id;
    };

    const auto firstBucket = runRound(collected);
    if (!collected)
        CHECK_FALSE(games.awayBag.objects.at(firstBucket));

    // A second placement reuses the freed FF form number when GC collected the first (13739 -> 13740).
    const auto secondBucket = runRound(true);
    if (collected)
        CHECK(games.homeBag.twins.at(secondBucket).form == games.homeBag.twins.at(firstBucket).form);

    // Guest takes a placed item (like pickpocketing 0:64B3D); published records and ordinary saves must accept it.
    games.host.HostItems()->Place({stolenCup, stolenItem, true});
    games.homeBag.objects[stolenCup] = games.awayBag.objects[stolenCup] = true;
    games.homeBag.stacks[stolenCup] = games.awayBag.stacks[stolenCup] = {stolenItem, 1};
    games.Frame(2);
    REQUIRE(games.guest.Items().PickUp(stolenCup));
    games.Frame(6);
    REQUIRE(games.host.HostItems()->CountStack(ben, stolenItem) == 1);

    const auto published = archive.Publish(games.host);
    REQUIRE(published);
    const auto opened = archive.Open();
    REQUIRE(opened);
    CHECK(opened->inventory.objects.empty());
    const auto guestRow = std::ranges::find(opened->characters, guestId, &Character::id);
    REQUIRE(guestRow != opened->characters.end());
    CHECK(guestRow->bag.contains(stolenItem));
    CHECK(guestRow->bag.at(stolenItem) == 1);

    const auto saved = OrdinarySave(games, archive);
    CHECK_FALSE(saved.game.empty());
    CHECK(games.host.SavePoint().has_value());
}
