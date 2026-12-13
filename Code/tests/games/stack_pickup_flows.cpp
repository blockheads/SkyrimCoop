#include <Messages/InventoryMessages.h>
#include <algorithm>
#include <fake/ChestGames.h>
#include <fake/FakeWorn.h>
#include <fake/SaveGames.h>
#include <initializer_list>
#include <join/Images.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
const ItemId sword{0x12EB7};
StackKey Heirloom()
{
    StackKey item{sword};
    item.owner = ItemId{0x51};
    item.enchantment = ItemId{0x4605A};
    item.enchantCharge = 1000;
    item.charge = 800.f;
    item.health = 1.4f;
    item.name = "Old Friend";
    return item;
}

void Put(FakeInventory& aNative, SubjectId aObject, const Quantity& aStack)
{
    aNative.objects[aObject] = true;
    aNative.stacks[aObject] = aStack;
}
} // namespace

TEST_CASE("Two guests reach for one heirloom. The winner keeps its owner, name, temper and enchantment",
          "[items][loose][stack][req:features/items:R2]")
{
    const Quantity heirloom{Heirloom(), 1};
    Party p;
    FakeInventory other;
    Game visitor(world, cy, ana, third, {.inventory = other});
    REQUIRE(p.host.Join(cy, {third}));
    for (auto* game : {&p.home, &p.away, &other})
        Put(*game, plate, heirloom);
    p.guest.Items().PickUp(plate);
    visitor.Items().PickUp(plate);
    const bool benFirst = GENERATE(true, false);
    for (auto* game : {benFirst ? &p.guest : &visitor, benFirst ? &visitor : &p.guest})
        for (const auto& packet : game->Outgoing())
            p.host.Bind(game == &visitor ? cy : ben).Receive(packet.bytes);
    for (int i = 0; i < 6; ++i)
    {
        p.host.UpdateAt(0);
        for (const auto& packet : p.host.Outgoing())
            (packet.destination == cy ? visitor : p.guest).Bind(ana).Receive(packet.bytes);
        p.guest.UpdateAt(0);
        visitor.UpdateAt(0);
        for (auto* game : std::initializer_list<Game*>{&p.host, &p.guest, &visitor})
            game->BetweenFrames();
    }
    const auto winner = benFirst ? ben : cy;
    CHECK(p.authority.CountStack(winner, heirloom.item) == 1);
    CHECK(p.authority.CountStack(winner, StackKey{sword}) == 0);
    CHECK(p.authority.CountStack(benFirst ? cy : ben, heirloom.item) == 0);
    CHECK((benFirst ? p.away : other).pickups == std::vector{heirloom});
    CHECK((benFirst ? other : p.away).pickups.empty());
    CHECK(p.away.bag[heirloom.item] + other.bag[heirloom.item] == 1);
    for (const auto* game : {&p.home, &p.away, &other})
        CHECK_FALSE(game->objects.at(plate));
}

TEST_CASE_METHOD(SaveGames, "An arriving bag replaces the native image by exact stack, then survives a save",
                 "[items][stack][save-sync][req:features/items:R2]")
{
    auto worn = Heirloom();
    worn.wornLeft = true;
    auto made = Heirloom();
    made.enchantment = {};
    made.weapon = true;
    made.charge = 0.f;
    made.effects = {{ItemId{335}, 1.5f, 0, 9, 8.f}, {ItemId{121}, 5.f, 2, 1, 4.f}};
    made.poison = ItemId{78};
    made.poisonCount = 5;
    auto inherited = made;
    inherited.owner = {};
    homeBag.bag[inherited] = 2;
    host.Items().Applied({inherited, 2});
    brought.bag[made] = 3;
    brought.bag[worn] = 1;
    StackKey quest{keepsake};
    quest.quest = true;
    // The host's save already has this world's bound list. A private record cannot create one.
    homeBag.bag[quest] = 1;
    host.Items().Applied({quest, 1});
    auto foreign = quest;
    foreign.name = "Other world's quest";
    brought.bag[foreign] = 1;
    awayBag.Adjust(worn, 0, 1);
    awayBag.Adjust(quest, 0, 1);
    CHECK(awayBag.bag.empty());
    brought.bag[StackKey{sword}] = 4;
    Put(homeBag, plate, {Heirloom(), 2});
    Arrive();
    CHECK(reader.inherited.at(inherited) == 2);
    CHECK(awayBag.bag[inherited] == 0);
    CHECK(awayBag.bag.at(made) == 3);
    CHECK(awayBag.bag.at(worn) == 1);
    CHECK_FALSE(awayBag.bag.contains(foreign));
    CHECK(awayBag.bag.at(quest) == 1);
    CHECK(awayBag.bag.at(StackKey{sword}) == 4);
    guest.Items().PickUp(plate);
    Frame(5);
    REQUIRE(awayBag.pickups == std::vector{Quantity{Heirloom(), 2}});
    const auto records = ReadRecords(SaveNow());
    REQUIRE(records);
    const auto& saved = records->characters.at(1).bag;
    CHECK(saved.at(made) == 3);
    CHECK(saved.at(worn) == 1);
    CHECK(saved.at(quest) == 1);
    CHECK(saved.at(StackKey{sword}) == 4);
    CHECK(saved.at(Heirloom()) == 2);
    CHECK_FALSE(saved.contains(inherited));
    const auto& objects = records->inventory.objects;
    const auto taken = std::ranges::find(objects, plate, &LooseItem::object);
    REQUIRE(taken != objects.end());
    CHECK(taken->item == Heirloom());
    CHECK(taken->count == 2);
    CHECK_FALSE(taken->present);
}

TEST_CASE("A placed stack of twenty joins the winner's existing arrows in one player pickup",
          "[items][loose][stack][req:general/once:R1]")
{
    const bool hostWins = GENERATE(true, false);
    const Quantity arrows{StackKey{ItemId{0x1397D}}, 20};
    Party p({{arrows.item, 3}}, {{arrows.item, 7}});
    Put(p.home, plate, arrows);
    Put(p.away, plate, arrows);
    auto& winner = hostWins ? p.host : p.guest;
    auto& native = hostWins ? p.home : p.away;
    auto& other = hostWins ? p.away : p.home;
    const auto adjustments = native.adjustments;
    REQUIRE_FALSE(winner.Items().Status()->objects.contains(plate));
    winner.Items().PickUp(plate);
    CHECK(native.objects.at(plate));
    CHECK(native.pickups.empty());
    p.Settle();
    CHECK(p.home.inspections == 1);
    CHECK(p.away.inspections == 0);
    CHECK(native.pickups == std::vector{arrows});
    CHECK(other.pickups.empty());
    CHECK(native.adjustments == adjustments);
    CHECK(native.deletes == 0);
    CHECK(other.deletes == 1);
    CHECK_FALSE(native.objects.at(plate));
    CHECK_FALSE(other.objects.at(plate));
    CHECK(p.home.bag.at(arrows.item) == (hostWins ? 23 : 3));
    CHECK(p.away.bag.at(arrows.item) == (hostWins ? 7 : 27));
    CHECK(p.authority.CountStack(ana, arrows.item) == p.home.bag.at(arrows.item));
    CHECK(p.authority.CountStack(ben, arrows.item) == p.away.bag.at(arrows.item));
}

TEST_CASE_METHOD(Party, "A second reach, replayed grant and stale presence cannot pick up a deleted reference",
                 "[items][loose][stack][req:features/items:E17]")
{
    away.reenter = [&] {
        guest.Items().PickUp(cup);
        guest.Items().Applied({plainMug, 1});
        guest.UpdateAt(0);
        guest.BetweenFrames();
    };
    guest.Items().PickUp(cup);
    Receive();
    host.UpdateAt(0);
    const auto approved = host.Outgoing();
    REQUIRE_FALSE(approved.empty());
    for (const auto& packet : approved)
        guest.Bind(ana).Receive(packet.bytes);
    guest.UpdateAt(0);
    guest.BetweenFrames();
    CHECK(guest.Outgoing().empty());
    REQUIRE(away.pickups.size() == 1);
    Settle();
    Session old(world, ana, ana);
    REQUIRE(old.Admit(ana));
    REQUIRE(old.Admit(ben));
    HostOutput(old).SendTo(ben, MessageFrom<NotifyLooseItem>({cup, plainMug, true}));
    guest.Bind(ana).Receive(old.Outgoing().front().bytes);
    for (const auto& packet : approved)
        guest.Bind(ana).Receive(packet.bytes);
    guest.Items().PickUp(cup);
    Settle();
    CHECK(home.inspections == 1);
    CHECK(away.pickupAttempts == 1);
    CHECK(away.bag.at(plainMug) == 1);
    CHECK(guest.Items().Status()->CountStack(plainMug) == 1);
    CHECK_FALSE(guest.Items().Status()->objects.at(cup).present);
    CHECK(authority.CountStack(ben, plainMug) == 1);
}

TEST_CASE_METHOD(Party, "A held reference without a release operation waits for the actual hand to change",
                 "[items][loose][stack][physics][req:features/physics:R2]")
{
    const bool holderWins = GENERATE(true, false);
    home.grips = false;
    CHECK_FALSE(Hold(host, home));
    home.held = cup;
    (holderWins ? host : guest).Items().PickUp(cup);
    Settle();
    CHECK(home.held == cup);
    CHECK(home.objects.at(cup));
    CHECK(home.removals == 0);
    CHECK(home.pickups.empty());
    home.held = plate;
    Settle();
    CHECK(home.held == plate);
    CHECK(home.releases == 0);
    CHECK_FALSE(home.objects.at(cup));
    CHECK(home.pickups.size() == (holderWins ? 1 : 0));
    CHECK(away.pickups.size() == (holderWins ? 0 : 1));
    CHECK(home.bag[plainMug] + away.bag[plainMug] == 1);
}

TEST_CASE_METHOD(ChestGames, "A refused quest item transfer leaves its bound list in the chest",
                 "[items][stack][alias][req:general/once:R4]")
{
    StackKey book{ItemId{0x39654}};
    book.alias = SubjectId{0x3964500000010};
    PutList(book);
    OpenChest();
    homeHolders.refuseBinding = true;
    guest.Holders().Use({there, HolderMove{HolderActions::Take, {book, 1}}});
    Settle();
    for (const auto* bag : {&home, &away})
    {
        CHECK(bag->aliasEvents == 0);
        CHECK(bag->holders.at(book.alias) == SubjectId{here.form});
        CHECK_FALSE(bag->bag.contains(book));
    }
    CHECK_FALSE(guest.Items().Status()->lastMove);
    REQUIRE(guest.Items().Status()->refusal);
    CHECK(guest.Items().Status()->refusal->reason == Reason::TransferFailed);
}

TEST_CASE_METHOD(Party, "A pickup consumed by a script is never manufactured again",
                 "[items][stack][loose][req:general/once:R1]")
{
    away.reenter = [&] {
        if (away.pickups.size() == 1 && away.writes == 1)
            --away.bag[plainMug];
    };
    guest.Items().PickUp(cup);
    Settle();
    CHECK(away.bag.at(plainMug) == 0);
    CHECK(away.adjustments == 0);
    CHECK(away.pickups.size() == 1);
    CHECK(guest.Items().Status()->CountStack(plainMug) == 0);
    CHECK(authority.CountStack(ben, plainMug) == 0);
    CHECK_FALSE(home.objects.at(cup));
}

TEST_CASE_METHOD(Party, "A native pickup can change owner and equipped hand before it returns",
                 "[items][stack][loose][req:features/items:E2]")
{
    auto before = Heirloom();
    before.owner = {};
    auto after = before;
    after.owner = ItemId{72};
    after.worn = true;
    Put(home, plate, {before, 1});
    Put(away, plate, {before, 1});
    const bool delayed = GENERATE(false, true);
    away.reenter = [&] {
        if (away.writes != 1)
            return;
        --away.bag[before];
        ++away.bag[after];
        guest.Items().Applied({before, 1});
        guest.Items().Applied({before, -1});
        guest.Items().Applied({after, 1});
        // The native reference can be unresolved as soon as 40533 returns.
        away.objects.erase(plate);
        away.reader = delayed;
    };
    guest.Items().PickUp(plate);
    Settle();
    if (delayed)
    {
        CHECK(away.pickups.size() == 1);
        away.reader = false;
        guest.Items().ReadersFinished();
        Settle();
    }
    CHECK(away.pickups.size() == 1);
    CHECK(away.adjustments == 0);
    CHECK(away.bag.at(before) == 0);
    CHECK(away.bag.at(after) == 1);
    CHECK(guest.Items().Status()->CountStack(before) == 0);
    CHECK(guest.Items().Status()->CountStack(after) == 1);
    CHECK(authority.CountStack(ben, before) == 0);
    CHECK(authority.CountStack(ben, after) == 1);
}

TEST_CASE_METHOD(Party, "The last check at pickup can see a new reader or a deleted reference",
                 "[items][stack][loose][req:features/items:E17]")
{
    const bool deleted = GENERATE(true, false);
    away.beforePickup = [&] {
        if (deleted)
            away.objects.at(cup) = false;
        else
            away.reader = true;
    };
    guest.Items().PickUp(cup);
    Settle();
    CHECK(away.pickupAttempts == 1);
    CHECK(away.pickups.empty());
    away.reader = false;
    guest.Items().ReadersFinished();
    Settle();
    CHECK(away.pickups.size() == (deleted ? 0 : 1));
    CHECK(away.bag[plainMug] == (deleted ? 0 : 1));
    CHECK(authority.CountStack(ben, plainMug) == away.bag[plainMug]);
    CHECK(away.adjustments == 0);
}

TEST_CASE_METHOD(Party, "A pending read after pickup keeps a second stack of the same base separate",
                 "[items][stack][loose][req:general/once:R1]")
{
    Put(home, plate, {plainMug, 3});
    Put(away, plate, {plainMug, 3});
    away.reenter = [&] {
        if (away.pickups.size() == 1)
        {
            --away.bag[plainMug];
            away.reader = true;
        }
    };
    guest.Items().PickUp(cup);
    guest.Items().PickUp(plate);
    Settle();
    REQUIRE(away.pickups == std::vector<Quantity>{{plainMug, 1}});
    CHECK(away.bag.at(plainMug) == 0);
    away.reader = false;
    guest.Items().ReadersFinished();
    Settle();
    CHECK(away.pickups == std::vector<Quantity>{{plainMug, 1}, {plainMug, 3}});
    CHECK(away.bag.at(plainMug) == 3);
    CHECK(away.adjustments == 0);
    CHECK(authority.CountStack(ben, plainMug) == 3);
    CHECK(guest.Items().Status()->CountStack(plainMug) == 3);
}

TEST_CASE("Character records retain distinct stacks of one base form",
          "[items][stack][save-sync][req:features/items:R2]")
{
    Character character{guestId, second};
    const auto add = [&](const StackKey& aItem) { REQUIRE(character.bag.emplace(aItem, 1).second); };
    StackKey item{sword};
    add(item);
    item.owner = ItemId{45};
    add(item);
    item.enchantment = ItemId{33};
    add(item);
    item.enchantCharge = 600;
    add(item);
    item.charge = 0.f;
    add(item);
    item.charge = 300.f;
    add(item);
    item.removeOnUnequip = true;
    add(item);
    item.health = 1.5f;
    add(item);
    item.name = "Old Friend";
    add(item);
    item.poison = ItemId{44};
    item.poisonCount = 1;
    add(item);
    item.poisonCount = 2;
    add(item);
    item.worn = true;
    add(item);
    item.wornLeft = true;
    add(item);
    item.cannotWear = true;
    add(item);
    item.quest = true;
    add(item);
    item = StackKey{ItemId{0x2E4FC}};
    add(item);
    item.soul = 4;
    add(item);
    item = StackKey{sword};
    item.effects = {{ItemId{78}, 1.5f, 2, 4, 10.f}};
    add(item);
    item.weapon = true;
    add(item);
    item.effects.front().duration = 7;
    add(item);
    item.effects.front().magnitude = 8.f;
    add(item);

    WorldSave save;
    save.key = {world, ActionId{1}};
    save.story = StoryId{8};
    save.characters.push_back(character);
    CHECK(ReadRecords(WriteRecords(save)) == save);
    save.version = 1;
    CHECK_FALSE(ReadRecords(WriteRecords(save)));
}

TEST_CASE_METHOD(Party, "A different placed book must match the host roll before either game removes it",
                 "[items][loose][stack][req:features/items:E1]")
{
    const bool rolled = GENERATE(true, false);
    const Quantity hostBook{StackKey{ItemId{43}}, 1};
    const Quantity localBook{StackKey{ItemId{71}}, 1};
    Put(home, plate, hostBook);
    Put(away, plate, localBook);
    if (rolled)
        away.leveled.insert(plate);
    guest.Items().PickUp(plate);
    Step();
    CHECK(home.objects.at(plate));
    CHECK(away.objects.at(plate));
    CHECK(authority.CountStack(ben, hostBook.item) == 0);
    Settle();
    CHECK(away.bag[localBook.item] == 0);
    if (rolled)
    {
        CHECK(away.pickups == std::vector{hostBook});
        CHECK(away.bag[hostBook.item] == 1);
        CHECK(authority.CountStack(ben, hostBook.item) == 1);
        CHECK_FALSE(away.objects.at(plate));
        CHECK_FALSE(home.objects.at(plate));
    }
    else
    {
        CHECK(away.stacks.at(plate) == localBook);
        CHECK(away.objects.at(plate));
        CHECK(home.objects.at(plate));
        CHECK(away.pickups.empty());
        host.Items().PickUp(plate);
        Settle();
        CHECK(home.pickups == std::vector{hostBook});
    }
}

TEST_CASE_METHOD(Party, "Clearing an item waits for telekinesis to end without releasing the spell",
                 "[items][loose][physics][telekinesis][req:features/physics:R2]")
{
    home.held = cup;
    home.telekinesis = true;
    guest.Items().PickUp(cup);
    Settle();
    CHECK(home.held == cup);
    CHECK(home.objects.at(cup));
    CHECK(home.releases == 0);
    CHECK(away.pickups == std::vector{Quantity{plainMug, 1}});
    home.held.reset();
    home.telekinesis = false;
    Settle();
    CHECK_FALSE(home.objects.at(cup));
    CHECK(home.deletes == 1);
    CHECK(home.releases == 0);
}

TEST_CASE("A pickup and a host debit of the same item share one native baseline in either order",
          "[loose][req:general/once:R1]")
{
    Party p({}, {{plainMug, 2}});
    const bool debitFirst = GENERATE(true, false);
    if (debitFirst)
        p.authority.Charge(ben, mug, 1, {Operation::Personal});
    Tap(p.guest);
    p.Receive();
    p.host.UpdateAt(0);
    if (!debitFirst)
        p.authority.Charge(ben, mug, 1, {Operation::Personal});
    REQUIRE(p.authority.CountStack(ben, plainMug) == 2);
    p.guest.Items().StackChanged(mug);
    p.Settle();
    CHECK(p.away.pickups.size() == 1);
    CHECK(p.away.bag.at(plainMug) == 2);
    CHECK(p.guest.Items().Status()->CountStack(plainMug) == 2);
    CHECK(p.authority.CountStack(ben, plainMug) == 2);
}

TEST_CASE_METHOD(Party, "A changed or refused stack leaves the world once without manufacturing a new item",
                 "[items][stack][req:general/once:R1][req:general/same-on-every-game:R1]")
{
    Tap(guest);
    Receive();
    host.UpdateAt(0);
    REQUIRE(authority.CountStack(ben, plainMug) == 1);
    SECTION("The original runs but refuses the pickup")
    {
        away.refusePickup = true;
    }
    SECTION("The count changes after approval")
    {
        ++away.stacks.at(cup).count;
    }
    SECTION("Skyrim still has a reference but no representable stack")
    {
        away.stacks.erase(cup);
    }
    Settle();
    CHECK(away.pickupAttempts == (away.refusePickup ? 1 : 0));
    CHECK_FALSE(away.objects.at(cup));
    CHECK_FALSE(home.objects.at(cup));
    CHECK(away.removals == 1);
    CHECK(away.bag[plainMug] == 0);
    CHECK(guest.Items().Status()->CountStack(plainMug) == 0);
    CHECK(authority.CountStack(ben, plainMug) == 0);
}

TEST_CASE_METHOD(Party, "A pending leveled book follows its reference through unload but never into a new life",
                 "[items][stack][req:features/items:E1][req:general/once:R4]")
{
    const bool newLife = GENERATE(false, true);
    const Quantity book{StackKey{ItemId{43}}, 1};
    Put(home, plate, book);
    Put(away, plate, {StackKey{ItemId{71}}, 1});
    away.leveled.insert(plate);
    REQUIRE(guest.Items().PickUp(plate));
    away.objects.erase(plate);
    Settle();
    REQUIRE(away.pickups.empty());
    if (newLife)
    {
        host.SetPlayer(ben, {{second.actor, LifeId{7}}});
        Settle();
    }
    away.objects[plate] = true;
    guest.Items().Appeared(world, plate);
    Settle();
    CHECK(away.pickups.size() == (newLife ? 0 : 1));
    CHECK(authority.CountStack(ben, book.item) == (newLife ? 0 : 1));
    CHECK(home.objects.at(plate) == newLife);
    CHECK(away.objects.at(plate) == newLife);
}

TEST_CASE_METHOD(SaveGames, "An unloaded roll awaiting a new tap does not hold a host save open",
                 "[items][stack][req:features/session:R3]")
{
    homeBag.leveled.insert(cup);
    homeBag.stacks[cup] = {StackKey{ItemId{71}}, 1};
    Tap(host);
    homeBag.stacks[cup] = {plainMug, 1};
    host.UpdateAt(now);
    homeBag.objects.erase(cup);
    Frame(3);
    REQUIRE(host.Items().Status()->refusal);
    REQUIRE(host.Items().Status()->refusal->roll);
    Frame(5);
    REQUIRE(writer.Write(host.SavePoint()));
    CHECK(writer.saves == 1);
    CHECK(homeBag.pickups.empty());
}

TEST_CASE("Unequip all rechecks each worn stack and the host sees both guest slots clear",
          "[inventory][worn-stacks][req:features/items:E15][req:features/items:R2]")
{
    StackKey coat{ItemId{0x12e49}}, hat{ItemId{0x12e4d}};
    coat.worn = hat.worn = true;
    Party party;
    for (const auto& item : {coat, hat})
    {
        party.away.bag[item] = 1;
        party.guest.Items().StackChanged(item.base);
    }
    party.Settle();
    REQUIRE(party.authority.CountStack(ben, coat) == 1);
    REQUIRE(party.authority.CountStack(ben, hat) == 1);
    Worn::FakeChanges native;
    native.Add(0x12e49, 0);
    native.Add(0x12e4d, 0);
    const auto unequip = [&](const Worn::Stack& stack) {
        StackKey item{ItemId{static_cast<uint32_t>(stack.pItem->Item)}};
        item.worn = true;
        REQUIRE(party.away.bag.erase(item) == 1);
        native.Unequip(stack.pItem, stack.pList);
        item.worn = false;
        party.away.bag[item] = 1;
        party.guest.Items().StackChanged(item.base);
    };
    REQUIRE(WornStacks::UnequipAllThenEngine([&] { return native.Worn(); }, unequip,
                                             [&] { native.EngineUnequipAll(); }));
    party.Settle();
    CHECK(native.FreedReads == 0);
    CHECK(native.Unequips == 2);
    for (auto item : {coat, hat})
    {
        CHECK(party.authority.CountStack(ben, item) == 0);
        item.worn = false;
        CHECK(party.authority.CountStack(ben, item) == 1);
        CHECK(party.away.bag.at(item) == 1);
        CHECK(party.authority.CountStack(ana, item) == 0);
    }
}
