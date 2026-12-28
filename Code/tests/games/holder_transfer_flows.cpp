#include <Messages/HolderMessages.h>
#include <Wire/NotifyMessageFactory.h>
#include <death/rules/Equipment.h>
#include <fake/ActorGames.h>
#include <fake/FakeHolders.h>
#include <fake/FakeQuests.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>
#include <game/GameInput.h>
#include <holders/rules/Transfer.h>

namespace
{
using namespace Coop;
using namespace Coop::Tests;
constexpr HolderMenu chest{0x1A001, 71};
constexpr ActorLife thirdBody{SubjectId{0x300000002}, LifeId{1}};
const StackKey sword{ItemId{0x12EB7}};

StackKey CoatedSword()
{
    auto blade = sword;
    blade.poison = kBrewed;
    blade.poisonCount = 3;
    blade.mixture = Mixture{true, {{ItemId{0x3eb42}, 10, 0, 5, 20}}};
    return blade;
}

bool IsContents(const Packet& aPacket)
{
    Wire::Buffer::Reader in(aPacket.bytes);
    WorldId stamp{};
    Wire::Read(in, stamp);
    const auto message = NotifyMessageFactory{}.Extract(in);
    REQUIRE(message);
    return MessageAs<NotifyHolderContents>(*message) != nullptr;
}

struct Player
{
    FakeInventory items;
    FakeCopies actors;
    FakeHolders menus{items};
    FakeQuests journal;
    FakeWorld objects;
    FixtureGame game;
    int receipts{};
    Player(PlayerId aPlayer, ActorLife aBody, WorldPort* apObjects = nullptr)
        : game(world, aPlayer, ana, aBody,
               {.inventory = items, .copies = &actors, .holders = &menus,
                .objects = apObjects ? apObjects : &objects, .quests = &journal})
    {
        menus.objects[chest.form].handle = chest.handle;
    }
    Bag& Contents()
    {
        return menus.objects.at(chest.form).items;
    }
    void Open(HolderMenu aMenu = chest)
    {
        game.Holders().Use({aMenu});
    }
    void Move(HolderAction aAction, int32_t aCount, const StackKey& aItem = sword, HolderMenu aMenu = chest)
    {
        game.Holders().Use({aMenu, HolderMove{aAction, {aItem, aCount}}});
    }
};

struct Players
{
    Player host{ana, first}, one{ben, second}, two{cy, thirdBody};
    bool together{true};
    uint64_t now{};
    explicit Players(const Bag& aBag = {}, bool aThird = true)
    {
        REQUIRE(host.game.Join(ana, {first}));
        REQUIRE(host.game.Join(ben, {second}, aBag));
        if (aThird)
            REQUIRE(host.game.Join(cy, {thirdBody}));
        Settle();
    }
    void Step()
    {
        now += 100;
        if (together)
            for (auto& packet : one.game.Outgoing())
                host.game.Bind(ben).Receive(std::move(packet.bytes));
        for (auto& packet : two.game.Outgoing())
            host.game.Bind(cy).Receive(std::move(packet.bytes));
        host.game.UpdateAt(now);
        for (auto& packet : host.game.Outgoing())
        {
            auto& player = packet.destination == ben ? one : two;
            if (IsContents(packet))
                ++player.receipts;
            player.game.Bind(ana).Receive(std::move(packet.bytes));
        }
        one.game.UpdateAt(now);
        two.game.UpdateAt(now);
        host.game.BetweenFrames();
        one.game.BetweenFrames();
        two.game.BetweenFrames();
    }
    void Settle()
    {
        for (int i = 0; i < 12; ++i)
            Step();
    }
};
} // namespace

TEST_CASE("A script-created tribute chest carries the host roll and accepts a take through its local twin",
          "[container-transfer][created][req:features/items:E1][req:features/items:R1]")
{
    Players p;
    const StackKey garnet{ItemId{0x63b42}};
    constexpr uint32_t form = 0xff010123;
    auto& made = p.host.objects.Put(form, ObjectKind::Chest);
    made.base = 0xf68ae;
    const auto local = p.one.objects.next;
    const auto other = ++p.two.objects.next;
    const Bag rolled{{garnet, 1}, {goldStack, 50}, {sword, 2}};
    p.host.menus.objects[form] = {made.address.handle, {}, rolled};
    p.one.menus.objects[local] = {local + 12, {}, {{goldStack, 8}}};
    p.two.menus.objects[other] = {other + 12};
    p.host.game.Objects().Inputs()->Created(made.address);
    p.Settle();
    REQUIRE(p.one.objects.births == std::vector{local});
    REQUIRE(p.two.objects.births == std::vector{other});
    CHECK(local != form);
    CHECK(p.one.objects.At(local).base == made.base);
    CHECK(p.one.menus.objects.at(local).items == rolled);
    CHECK(p.two.menus.objects.at(other).items == rolled);
    const HolderMenu menu{local, local + 12};
    p.one.Open(menu);
    p.Settle();
    SECTION("The guest takes one sword and the other game sees the same roll")
    {
        p.two.Open({other, other + 12});
        p.Settle();
        p.one.Move(HolderActions::Take, 1, sword, menu);
        p.Settle();
        const Bag remaining{{garnet, 1}, {goldStack, 50}, {sword, 1}};
        CHECK(p.one.items.bag == Bag{{sword, 1}});
        CHECK(p.host.game.HostItems()->CountStack(ben, sword) == 1);
        CHECK(p.host.menus.objects.at(form).items == remaining);
        CHECK(p.one.menus.objects.at(local).items == remaining);
        CHECK(p.two.menus.objects.at(other).items == remaining);
    }
    SECTION("Only the open reader gets a change and closing retires the last watch")
    {
        const auto count = p.two.receipts;
        p.one.Move(HolderActions::Take, 1, sword, menu);
        p.Settle();
        CHECK(p.two.receipts == count);
        CHECK(p.one.menus.objects.at(local).items.at(sword) == 1);
        p.one.game.Holders().Use({});
        p.Settle();
        const auto reads = p.host.menus.reads;
        p.host.menus.objects.at(form).items.erase(garnet);
        p.host.game.Holders().Changed(form);
        p.Settle();
        CHECK(p.host.menus.reads == reads);
        CHECK(p.two.receipts == count);
        p.two.Open({other, other + 12});
        p.Settle();
        CHECK(p.two.menus.objects.at(other).items == Bag{{sword, 1}, {goldStack, 50}});
    }
    SECTION("A waiting take cannot cross into a second allocation of the host form")
    {
        p.host.menus.reading = true;
        p.one.Move(HolderActions::Take, 1, sword, menu);
        p.Step();
        ++made.address.handle;
        p.host.menus.objects.at(form).handle = made.address.handle;
        p.host.game.Objects().Inputs()->Created(made.address);
        p.Settle();
        p.host.menus.reading = false;
        p.Settle();
        CHECK(p.one.objects.At(local).state.flags.deleted);
        CHECK(p.host.menus.objects.at(form).items == rolled);
        CHECK(p.one.items.bag.empty());
        CHECK_FALSE(p.one.menus.notices.empty());
    }
}

TEST_CASE("A late arrival uses the saved tribute chest until opening it",
          "[container-transfer][created][req:features/items:R1][req:general/arriving-later:R1]")
{
    Player host(ana, first);
    REQUIRE(host.game.Join(ana, {first}));
    constexpr uint32_t form = 0xff010123;
    auto& made = host.objects.Put(form, ObjectKind::Chest);
    made.base = 0xf68ae;
    host.menus.objects[form] = {made.address.handle, {}, {{sword, 2}}};
    host.game.Objects().Inputs()->Created(made.address);
    for (int i = 0; i < 8; ++i)
    {
        host.game.UpdateAt(0);
        host.game.BetweenFrames();
    }
    const auto reads = host.menus.reads;
    REQUIRE(host.game.Join(ben, {second}));
    for (int i = 0; i < 6; ++i)
    {
        host.game.UpdateAt(0);
        host.game.BetweenFrames();
        for (const auto& packet : host.game.Outgoing())
            CHECK_FALSE(IsContents(packet));
    }
    CHECK(host.menus.reads == reads);
}

TEST_CASE("A guest takes part of an exact stack and stores it again", "[container-transfer][req:features/items:R2]")
{
    Players p;
    auto named = sword;
    named.name = "Ash";
    named.health = 1.4f;
    named.charge = 30;
    named.enchantment = ItemId{72};
    p.host.Contents() = {{sword, 1}, {named, 5}};
    p.one.Open();
    p.two.Open();
    p.Settle();
    CHECK(p.one.Contents() == p.host.Contents());
    p.host.menus.chunk = 2;
    p.one.Move(HolderActions::Take, 3, named);
    p.Settle();
    CHECK(p.one.items.bag.at(named) == 3);
    CHECK(p.host.Contents().at(named) == 2);
    p.one.Move(HolderActions::Store, 2, named);
    p.Settle();
    CHECK(p.one.items.bag.at(named) == 1);
    CHECK(p.host.Contents() == Bag{{sword, 1}, {named, 4}});
    CHECK(p.two.Contents() == p.host.Contents());
    CHECK(p.host.menus.transfers.empty());
    CHECK(p.one.menus.transfers.empty());
    CHECK(p.two.menus.transfers.empty());
}

TEST_CASE("Cell initialization cannot give a visitor a private chest roll before the first open",
          "[container-transfer][loot][item-menu][req:features/items:E1]")
{
    Players p;
    GameInput input;
    input.loot = LootWorld::Guest;
    input.playing = true;
    // 16129 produces no container event. The base coins can already be in both native lists.
    p.host.Contents()[goldStack] = p.one.Contents()[goldStack] = 3;
    if (AllowLoot(LootWorld::Home, LootOwner::Container, LootStep::Initialize))
        p.host.menus.rolls[chest.form] = {{sword, 1}};
    if (AllowLoot(input.loot.load(), LootOwner::Container, LootStep::Initialize))
        p.one.menus.rolls[chest.form] = {{goldStack, 99}};
    p.Settle();
    CHECK(p.one.menus.rolls.empty());
    CHECK(p.one.receipts == 0);
    CHECK(p.host.menus.reads == 0);

    p.host.menus.reading = true;
    input.OpenHolder({chest});
    input.Deliver(p.one.game, true);
    p.Settle();
    REQUIRE_FALSE(input.CanTransfer(chest.handle));
    CHECK(p.one.Contents() == Bag{{goldStack, 3}});
    p.one.menus.reading = true;
    p.host.menus.reading = false;
    p.Settle();
    REQUIRE(p.one.receipts == 1);
    CHECK_FALSE(input.CanTransfer(chest.handle));
    p.one.menus.reading = false;
    p.Settle();
    CHECK(p.one.Contents() == Bag{{goldStack, 3}, {sword, 1}});
    CHECK(input.CanTransfer(chest.handle));
    CHECK_FALSE(input.CanTransfer(chest.handle + 1));
    CHECK(p.two.receipts == 0);

    // Equal contents still need a fresh reply, even if Skyrim reuses the handle.
    input.OpenHolder({});
    REQUIRE_FALSE(input.CanTransfer(chest.handle));
    input.OpenHolder({chest});
    input.Deliver(p.one.game, true);
    p.host.menus.reading = true;
    p.Settle();
    CHECK_FALSE(input.CanTransfer(chest.handle));
    p.host.menus.reading = false;
    p.Settle();
    CHECK(p.one.receipts == 2);
    CHECK(input.CanTransfer(chest.handle));
    input.playing = false;
    CHECK_FALSE(input.CanTransfer(chest.handle));
}

TEST_CASE("The first chest list keeps a shared quest item separate from extra local stacks of its base",
          "[loot][container-transfer][req:features/items:E4][req:features/items:R2]")
{
    Players p;
    const StackKey journal{ItemId{0x39654}};
    auto book = journal;
    book.alias = SubjectId{(uint64_t{0x39645} << 32) | 16};
    book.quest = true;
    auto extra = journal;
    extra.owner = ItemId{0x13479};
    for (auto* side : {&p.host, &p.one, &p.two})
    {
        side->items.holders[book.alias] = SubjectId{chest.form};
        side->items.bound[book.alias] = book;
    }
    p.host.Contents() = {{journal, 1}};
    p.one.Contents() = {{journal, 2}, {extra, 1}};

    GameInput input;
    input.playing = true;
    input.loot = LootWorld::Guest;
    input.OpenHolder({chest});
    input.Deliver(p.one.game, true);
    REQUIRE_FALSE(input.CanTransfer(chest.handle));
    p.Settle();
    REQUIRE(input.CanTransfer(chest.handle));
    CHECK(p.one.Contents() == Bag{{journal, 1}});
    CHECK(p.one.menus.writes == 2);
    CHECK(p.one.items.holders.at(book.alias) == SubjectId{chest.form});
    CHECK(p.one.items.aliasEvents == 0);
    CHECK(p.one.items.bag.empty());

    input.holders.Post({chest, HolderMove{HolderActions::Take, {book, 1}}});
    input.Deliver(p.one.game, true);
    p.Settle();
    for (auto* side : {&p.host, &p.one, &p.two})
    {
        CHECK(side->items.aliasEvents == 1);
        CHECK(side->items.bag == Bag{{book, 1}});
        CHECK(side->items.holders.at(book.alias) == SubjectId{0x14});
    }
    CHECK(p.one.Contents() == p.host.Contents());
    CHECK(p.one.menus.notices.empty());
}

TEST_CASE("A guest's chest can match late on the same opening without another host answer",
          "[loot][container-transfer][item-menu][req:features/items:R1]")
{
    Players p;
    GameInput input;
    input.playing = true;
    input.loot = LootWorld::Guest;
    p.one.Contents() = {{sword, 1}};
    p.one.menus.refuse = true;
    input.OpenHolder({chest});
    input.Deliver(p.one.game, true);
    for (int frame = 0; frame < 6; ++frame)
        p.Step();
    REQUIRE(p.one.receipts == 1);
    CHECK_FALSE(input.CanTransfer(chest.handle));
    p.one.menus.reading = true;
    p.one.menus.refuse = false;
    p.Settle();
    CHECK_FALSE(input.CanTransfer(chest.handle));
    CHECK(p.one.menus.notices.empty());
    CHECK(p.one.menus.writes == 0);
    p.one.menus.reading = false;
    p.Settle();
    CHECK(input.CanTransfer(chest.handle));
    CHECK(p.one.Contents().empty());
    CHECK(p.one.menus.writes == 1);
    CHECK(p.one.menus.notices.empty());
    CHECK(p.one.receipts == 1);
}

TEST_CASE("A guest waits for a submitted list edit to show up without repeating it",
          "[loot][container-transfer][req:features/items:R1][req:general/once:R1]")
{
    Players p;
    GameInput input;
    input.playing = true;
    input.loot = LootWorld::Guest;
    p.host.Contents() = {{sword, 1}};
    p.one.menus.duringWrite = [&] { p.one.Contents().clear(); };
    input.OpenHolder({chest});
    input.Deliver(p.one.game, true);
    for (int frame = 0; frame < 6; ++frame)
        p.Step();
    REQUIRE_FALSE(input.CanTransfer(chest.handle));
    REQUIRE(p.one.menus.writes == 1);
    p.one.Contents()[sword] = 1;
    p.Settle();
    CHECK(input.CanTransfer(chest.handle));
    CHECK(p.one.menus.writes == 1);
    CHECK(p.one.menus.notices.empty());
}

TEST_CASE("The guest can pick a pocket once the copy has a process to remove its extra worn piece",
          "[loot][container-transfer][req:features/items:E10]")
{
    Players p;
    constexpr uint32_t form = 0x3de8d;
    p.host.actors.population = std::vector<NpcObservation>{{form, 91, Dressed(guard)}};
    p.host.menus.objects[form] = {91, {}, {{goldStack, 3}}, true};
    p.Settle();
    const HolderMenu pockets{p.one.actors.actors.at(NpcSubject(form)).key.form, 92, true};
    auto worn = sword;
    worn.worn = true;
    auto& local = p.one.menus.objects[pockets.form];
    local = {pockets.handle, {}, {{goldStack, 3}, {worn, 1}}, false};
    GameInput input;
    input.playing = true;
    input.loot = LootWorld::Guest;
    input.OpenHolder({pockets});
    input.Deliver(p.one.game, true);
    for (int frame = 0; frame < 6; ++frame)
        p.Step();
    REQUIRE(p.one.receipts == 1);
    CHECK_FALSE(input.CanTransfer(pockets.handle));
    CHECK(p.one.menus.writes == 0);
    local.process = true;
    p.Settle();
    CHECK(input.CanTransfer(pockets.handle));
    CHECK(local.items == Bag{{goldStack, 3}});
    CHECK(p.one.menus.writes == 1);
    CHECK(p.one.menus.mismatches.empty());
}

TEST_CASE("A guest picks a pocket from the host's roll and only the owner adds death items",
          "[container-transfer][loot][req:general/same-on-every-game:R5][req:features/items:E2]")
{
    Players p;
    constexpr uint32_t form = 0x3de8d;
    constexpr ItemId owner{0x3df17};
    p.host.actors.population = std::vector<NpcObservation>{{form, 91, Dressed(guard)}};
    auto& original = p.host.menus.objects[form];
    original = {91, owner, {}, true};
    GameInput local, remote;
    local.playing = true;
    remote.playing = true;
    remote.loot = LootWorld::Guest;
    if (AllowLoot(local.loot.load(), LootOwner::Npc, LootStep::Leveled))
        p.host.menus.rolls[form] = {{sword, 1}};
    p.Settle();
    const HolderMenu pockets{p.one.actors.actors.at(NpcSubject(form)).key.form, 92, true};
    auto& copy = p.one.menus.objects[pockets.form];
    copy = {pockets.handle, owner, {{goldStack, 35}}, true}; // stale, already in the image
    if (AllowLoot(remote.loot.load(), LootOwner::Npc, LootStep::Leveled))
        p.one.menus.rolls[pockets.form] = {{goldStack, 99}};
    CHECK(p.one.menus.rolls.empty());
    remote.OpenHolder({pockets});
    remote.Deliver(p.one.game, true);
    REQUIRE_FALSE(remote.CanTransfer(pockets.handle)); // before Skyrim's chance roll and alarm
    p.Settle();
    REQUIRE(remote.CanTransfer(pockets.handle));
    REQUIRE(copy.items == Bag{{sword, 1}});
    p.one.Move(HolderActions::Steal, 1, sword, pockets);
    p.Settle();
    auto stolen = sword;
    stolen.owner = owner;
    CHECK(p.one.items.bag == Bag{{stolen, 1}});
    CHECK(p.host.menus.rolls.at(form).at(sword) == 0);
    REQUIRE(copy.items.empty());

    p.host.actors.population->front().actor->state.dead = true;
    if (AllowLoot(local.loot.load(), LootOwner::Npc, LootStep::Death))
    {
        original.items[goldStack] = 7;
        local.holderChanges.Post(form);
    }
    if (AllowLoot(remote.loot.load(), LootOwner::Copy, LootStep::Death))
        copy.items[goldStack] = 33;
    CHECK(copy.items.empty());
    local.Deliver(p.host.game, true);
    p.Settle();
    REQUIRE(copy.items == Bag{{goldStack, 7}});
    p.one.Move(HolderActions::Take, 7, goldStack, pockets);
    p.Settle();
    CHECK(original.items.empty());
    CHECK(copy.items.empty());
    CHECK(p.one.items.bag == Bag{{stolen, 1}, {goldStack, 7}});
}

TEST_CASE("A placed chest waits for a current menu request before rolling the host's loot",
          "[container-transfer][item-menu][req:features/items:E1]")
{
    Players p;
    p.host.menus.untouched = chest.form;
    p.host.menus.rolls[chest.form] = {{sword, 1}};
    GameInput input;
    input.playing = true;
    input.appeared.Post(SubjectId{chest.form});
    input.holderChanges.Post(chest.form);
    input.Deliver(p.host.game, true);
    p.one.game.Holders().Changed(chest.form);
    p.Settle();
    CHECK(p.host.menus.untouched == chest.form);
    CHECK(p.one.receipts == 0);

    auto stale = chest;
    ++stale.handle;
    p.one.Open(stale);
    p.Settle();
    CHECK(p.host.menus.untouched == chest.form);
    p.host.menus.reading = true;
    p.one.Open();
    p.Settle();
    REQUIRE(p.host.menus.untouched == chest.form);
    REQUIRE(p.one.Contents().empty());
    p.host.menus.reading = false;
    p.Settle();
    CHECK(p.host.menus.untouched == 0);
    CHECK(p.one.Contents() == Bag{{sword, 1}});
    CHECK(p.two.receipts == 0);
}

TEST_CASE("A queued open cannot roll a chest after the guest loses control",
          "[container-transfer][item-menu][req:features/items:E1]")
{
    Players p;
    p.host.menus.untouched = chest.form;
    GameInput input;
    input.playing = true;
    input.holders.Post({chest});
    SECTION("The seat is being installed")
    {
        input.Deliver(p.one.game, false);
    }
    SECTION("Travel stopped player actions")
    {
        input.playing = false;
        input.Deliver(p.one.game, true);
        input.playing = true;
    }
    input.Deliver(p.one.game, true);
    p.Settle();
    CHECK(p.host.menus.untouched == chest.form);
    CHECK(p.one.receipts == 0);
}

TEST_CASE("A player opens, stores one named sword and closes before the next frame",
          "[container-transfer][item-menu][req:features/items:R2]")
{
    auto heirloom = sword;
    heirloom.name = "Old Friend";
    heirloom.health = 1.4f;
    Players p;
    const bool atHost = GENERATE(true, false);
    auto& owner = atHost ? p.host : p.one;
    owner.items.bag = {{sword, 1}, {heirloom, 1}};
    owner.game.Items().StackChanged(sword.base);
    p.Settle();
    GameInput input;
    input.playing = true;
    input.holders.Post({chest});
    input.holders.Post({chest, HolderMove{HolderActions::Store, {heirloom, 1}}});
    input.holders.Post({});
    input.Deliver(owner.game, true);
    p.Settle();
    CHECK(p.host.Contents() == Bag{{heirloom, 1}});
    CHECK(p.host.game.HostItems()->CountStack(atHost ? ana : ben, heirloom) == 0);
    CHECK(owner.items.CountStack(heirloom) == 0);
    CHECK(owner.items.CountStack(sword) == 1);
    p.one.Open();
    p.Settle();
    CHECK(p.one.Contents() == p.host.Contents());
}

TEST_CASE("A guest's take-all that closes its menu still empties its own chest, once",
          "[container-transfer][item-menu][req:features/items:R1][req:general/once:R1]")
{
    // What the guest has just taken must not stay in its own copy of the closed chest.
    Players p;
    p.host.Contents() = {{sword, 1}, {goldStack, 50}};
    p.one.Open();
    p.Settle();
    REQUIRE(p.one.Contents() == p.host.Contents());
    const auto twoBefore = p.two.Contents();
    GameInput input;
    input.playing = true;
    input.holders.Post({chest, HolderMove{HolderActions::Take, {sword, 1}}});
    input.holders.Post({chest, HolderMove{HolderActions::Take, {goldStack, 50}}});
    input.holders.Post({});
    input.Deliver(p.one.game, true);
    p.Settle();
    CHECK(p.host.Contents().empty());
    CHECK(p.one.Contents().empty());
    CHECK(p.one.items.bag == Bag{{sword, 1}, {goldStack, 50}});
    CHECK(p.host.game.HostItems()->CountStack(ben, sword) == 1);
    CHECK(p.host.game.HostItems()->CountStack(ben, goldStack) == 50);
    CHECK(p.host.items.bag.empty());
    // A player who never opened it still sees the host's list when it does.
    CHECK(p.two.Contents() == twoBefore);
    p.two.Open();
    p.Settle();
    CHECK(p.two.Contents().empty());
}

TEST_CASE("The host's roll of a placed chest reaches every closed copy; a late joiner keeps the image's",
          "[container-transfer][req:features/items:E1][req:general/same-on-every-game:R5]")
{
    // A guest never rolls a placed container (AllowLoot), so one the host rolls after the join must reach it.
    Players p({}, false);
    p.host.Contents() = {{sword, 1}, {goldStack, 12}};
    p.host.game.Holders().Rolled(chest.form);
    p.Settle();
    CHECK(p.one.Contents() == p.host.Contents());
    CHECK(p.one.menus.writes > 0);
    CHECK(p.host.items.bag.empty());
    CHECK(p.one.items.bag.empty());

    // A joiner after the roll loads the host's image, which already holds it (the save carries the changes).
    p.two.Contents() = p.host.Contents();
    REQUIRE(p.host.game.Join(cy, {thirdBody}));
    p.Settle();
    CHECK(p.two.Contents() == p.host.Contents());

    // A guest's game never publishes: its own roll call changes nothing anywhere else.
    p.one.Contents()[goldStack] = 99;
    p.one.game.Holders().Rolled(chest.form);
    p.Settle();
    CHECK(p.host.Contents()[goldStack] == 12);
    CHECK(p.two.Contents()[goldStack] == 12);
    p.one.Contents()[goldStack] = 12;

    // Any other change to a closed chest is not sent: a guest sees it when it opens the chest.
    const auto shown = p.one.Contents();
    p.host.Contents()[sword] = 3;
    p.host.game.Holders().Changed(chest.form);
    p.Settle();
    CHECK(p.one.Contents() == shown);
    p.one.Open();
    p.Settle();
    CHECK(p.one.Contents() == p.host.Contents());
}

TEST_CASE("A placed chest rolled on the host under a load reaches a joiner whose image carries none of it",
          "[container-transfer][req:features/items:E1][req:general/same-on-every-game:R5]")
{
    // 16128 skips CHANGE_REFR_LEVELED_INVENTORY (0x8000000) and 16054's unforced 0x20 is ignored during a load,
    // so 19528 writes no inventory for that chest into the save image and the joiner's copy loads empty.
    Player host{ana, first}, one{ben, second}, two{cy, thirdBody};
    uint64_t now{};
    const auto settle = [&] {
        for (int i = 0; i < 12; ++i)
        {
            now += 100;
            for (auto& packet : one.game.Outgoing())
                host.game.Bind(ben).Receive(std::move(packet.bytes));
            for (auto& packet : two.game.Outgoing())
                host.game.Bind(cy).Receive(std::move(packet.bytes));
            host.game.UpdateAt(now);
            for (auto& packet : host.game.Outgoing())
                (packet.destination == ben ? one : two).game.Bind(ana).Receive(std::move(packet.bytes));
            one.game.UpdateAt(now);
            two.game.UpdateAt(now);
            host.game.BetweenFrames();
            one.game.BetweenFrames();
            two.game.BetweenFrames();
        }
    };

    // Rolled under a load before the session opened: Skyrim recorded no change flag, only the holder port knows.
    host.Contents() = {{sword, 1}, {goldStack, 12}};
    host.menus.loadRolls.push_back(chest.form);
    REQUIRE(host.game.Join(ana, {first}));
    settle();

    // First joiner gets nothing from the save image; the chest is announced once for the join.
    const auto readsBeforeOne = host.menus.reads;
    REQUIRE(one.Contents().empty());
    REQUIRE(host.game.Join(ben, {second}));
    settle();
    CHECK(host.menus.reads == readsBeforeOne + 1);
    CHECK(one.Contents() == host.Contents());
    CHECK(one.menus.writes > 0);
    const auto firstWrites = one.menus.writes;
    settle();
    CHECK(host.menus.reads == readsBeforeOne + 1);

    // A joiner that already holds the same contents receives the roll once and changes nothing.
    two.Contents() = host.Contents();
    REQUIRE(host.game.Join(cy, {thirdBody}));
    settle();
    CHECK(host.menus.reads == readsBeforeOne + 2);
    CHECK(two.Contents() == host.Contents());
    CHECK(two.menus.writes == 0);
    CHECK(one.Contents() == host.Contents());
    CHECK(one.menus.writes == firstWrites);
}

TEST_CASE("A placed chest rolled in solo play is not announced at a join",
          "[container-transfer][req:features/items:E1][req:general/same-on-every-game:R5]")
{
    // Outside a load Skyrim flags 0x8000000 and the save image carries the chest, so LoadRolls stays empty.
    Player host{ana, first}, one{ben, second}, two{cy, thirdBody};
    uint64_t now{};
    const auto settle = [&] {
        for (int i = 0; i < 12; ++i)
        {
            now += 100;
            for (auto& packet : one.game.Outgoing())
                host.game.Bind(ben).Receive(std::move(packet.bytes));
            for (auto& packet : two.game.Outgoing())
                host.game.Bind(cy).Receive(std::move(packet.bytes));
            host.game.UpdateAt(now);
            for (auto& packet : host.game.Outgoing())
                (packet.destination == ben ? one : two).game.Bind(ana).Receive(std::move(packet.bytes));
            one.game.UpdateAt(now);
            two.game.UpdateAt(now);
            host.game.BetweenFrames();
            one.game.BetweenFrames();
            two.game.BetweenFrames();
        }
    };

    host.Contents() = {{sword, 1}, {goldStack, 12}};
    REQUIRE(host.menus.loadRolls.empty());
    REQUIRE(host.game.Join(ana, {first}));
    settle();

    const auto readsBefore = host.menus.reads;
    one.Contents() = host.Contents();
    REQUIRE(host.game.Join(ben, {second}));
    settle();
    CHECK(host.menus.reads == readsBefore);
    CHECK(one.menus.reads == 0);
    CHECK(one.menus.writes == 0);
    CHECK(one.Contents() == host.Contents());

    // Even an empty copy receives no announcement when the roll was not made under a load.
    REQUIRE(two.Contents().empty());
    REQUIRE(host.game.Join(cy, {thirdBody}));
    settle();
    CHECK(host.menus.reads == readsBefore);
    CHECK(two.Contents().empty());
}

TEST_CASE("A roll that arrives while its chest is open is answered by the contents the menu took",
          "[container-transfer][req:features/items:E1][req:general/once:R1]")
{
    Players p;
    constexpr HolderMenu other{0x1A002, 72};
    for (auto* side : {&p.host, &p.one, &p.two})
        side->menus.objects[other.form].handle = other.handle;
    p.host.Contents() = {{sword, 1}, {goldStack, 12}};
    p.one.Open();
    p.Settle();
    p.host.game.Holders().Rolled(chest.form);
    p.Settle();
    // Take All: the menu closes before the host's answer.
    p.one.Move(HolderActions::Take, 1);
    p.one.Move(HolderActions::Take, 12, goldStack);
    p.one.game.Holders().Use({});
    p.Settle();
    REQUIRE(p.one.Contents().empty());

    p.one.Open(other);
    p.Settle();
    p.one.game.Holders().Use({});
    p.Settle();
    const auto reads = p.one.menus.reads;
    p.Settle();
    CHECK(p.one.menus.reads == reads);
    p.one.Contents()[sword] = 1; // A change of this game alone.
    p.one.game.Holders().Changed(chest.form);
    p.Settle();
    CHECK(p.one.Contents() == Bag{{sword, 1}});
}

TEST_CASE("A store rereads the remaining poison doses before sending the selection",
          "[potions][container-transfer][req:features/items:R2]")
{
    const auto blade = CoatedSword();
    Players p({{blade, 1}});
    p.one.Open();
    p.Settle();
    REQUIRE(p.host.game.HostItems()->CountStack(ben, blade) == 1);
    auto used = blade;
    --used.poisonCount;
    // Skyrim spent a dose in place. There was no TESContainerChangedEvent.
    p.one.items.bag.erase(blade);
    p.one.items.bag[used] = 1;
    GameInput input;
    input.playing = true;
    input.holders.Post({chest, HolderMove{HolderActions::Store, {used, 1}}});
    input.Deliver(p.one.game, true);
    p.Settle();
    CHECK(p.host.Contents() == Bag{{used, 1}});
    CHECK(p.one.items.CountStack(used) == 0);
    CHECK(p.host.game.HostItems()->CountStack(ben, blade) == 0);
    CHECK(p.host.game.HostItems()->CountStack(ben, used) == 0);
}

TEST_CASE("Take All uses the host's fresh roll and theft marks only the unowned non-gold stack",
          "[container-transfer][req:features/items:E1][req:features/items:E2][req:party/the-partys:R5]")
{
    Players p;
    auto owned = sword;
    owned.owner = ItemId{17};
    p.host.menus.objects.at(chest.form).owner = ItemId{0x1347B};
    p.host.menus.untouched = chest.form;
    p.host.menus.rolls[chest.form] = {{sword, 1}, {goldStack, 20}};
    p.host.Contents()[owned] = 1;
    p.one.Contents() = {{StackKey{ItemId{77}}, 2}};
    p.one.Open();
    p.two.Open();
    p.Settle();
    REQUIRE(p.one.Contents() == Bag{{sword, 1}, {owned, 1}, {goldStack, 20}});
    REQUIRE(p.two.Contents() == p.one.Contents());
    for (const auto& [item, count] : p.one.Contents())
        p.one.Move(HolderActions::Steal, count, item);
    p.Settle();
    auto stolen = sword;
    stolen.owner = ItemId{0x1347B};
    CHECK(p.host.menus.rolls.at(chest.form).at(sword) == 0);
    CHECK(p.host.menus.rolls.at(chest.form).at(goldStack) == 0);
    CHECK(p.one.items.bag == Bag{{stolen, 1}, {owned, 1}, {goldStack, 20}});
    CHECK(p.host.game.HostItems()->CountStack(ben, stolen) == 1);
    CHECK(p.host.game.HostItems()->CountStack(ben, goldStack) == 20);
    CHECK(p.host.game.HostItems()->CountStack(ana, goldStack) == 0);
    CHECK(p.host.items.bag.empty());
    CHECK(p.two.items.bag.empty());
    CHECK(p.host.Contents().empty());
    CHECK(p.one.Contents().empty());
    CHECK(p.two.Contents().empty());
}

TEST_CASE("A second guest cannot take a spent roll from its retained list",
          "[loot][container-transfer][req:features/items:E14][req:general/once:R1]")
{
    Players p;
    auto blade = CoatedSword();
    blade.owner = ItemId{0x13486};
    p.host.menus.rolls[chest.form] = {{blade, 1}};
    p.one.Open();
    p.Settle();
    REQUIRE(p.one.Contents() == Bag{{blade, 1}});
    p.one.Move(HolderActions::Take, 1, blade);
    p.Settle();
    REQUIRE(p.host.menus.rolls.at(chest.form).at(blade) == 0);
    REQUIRE(p.one.items.bag == Bag{{blade, 1}});

    p.two.Open();
    p.Settle();
    REQUIRE(p.two.receipts > 0);
    CHECK(p.two.Contents().empty());
    p.two.Move(HolderActions::Take, 1, blade);
    p.Settle();
    CHECK(p.host.game.HostItems()->CountStack(ben, blade) == 1);
    CHECK(p.host.game.HostItems()->CountStack(cy, blade) == 0);
    CHECK(p.two.items.bag.empty());
    CHECK(p.host.menus.rolls.at(chest.form).at(blade) == 0);
}

TEST_CASE("Two stores of the last sword spend it once even before the bag notice arrives",
          "[container-transfer][req:general/once:R1]")
{
    Players p({{sword, 1}});
    p.one.Open();
    p.one.Move(HolderActions::Store, 1);
    p.one.Move(HolderActions::Store, 1);
    p.Settle();
    CHECK(p.host.Contents() == Bag{{sword, 1}});
    CHECK(p.host.game.HostItems()->CountStack(ben, sword) == 0);
    CHECK(p.one.items.bag[sword] == 0);
}

TEST_CASE("Host and guests share one order while reading the last item", "[container-transfer][req:features/items:R1]")
{
    Players p;
    p.host.Contents()[sword] = 1;
    p.host.Open();
    p.one.Open();
    p.two.Open();
    p.Settle();
    p.host.menus.reading = true;
    p.one.Move(HolderActions::Take, 1);
    p.Settle();
    SECTION("The host also presses")
    {
        p.host.Move(HolderActions::Take, 1);
    }
    SECTION("Another guest also presses")
    {
        p.two.Move(HolderActions::Take, 1);
    }
    p.Settle();
    CHECK(p.host.menus.writes == 0);
    CHECK(p.one.items.bag.empty());
    p.two.menus.reading = true;
    p.host.menus.reading = false;
    p.Settle();
    CHECK(p.host.menus.writes == 1);
    CHECK(p.one.items.bag.at(sword) == 1);
    CHECK(p.one.Contents().empty());
    CHECK(p.host.Contents().empty());
    CHECK(p.two.Contents().at(sword) == 1);
    CHECK(p.host.items.bag.empty());
    CHECK(p.two.items.bag.empty());
    p.two.menus.reading = false;
    p.Settle();
    CHECK(p.two.Contents().empty());
    CHECK(p.two.menus.Hover());
    CHECK(p.host.menus.Hover());
}

TEST_CASE("A stale selection and a refused native change cannot grant an item",
          "[container-transfer][req:general/once:R4]")
{
    Players p;
    p.host.Contents()[sword] = 1;
    p.one.Open();
    p.Settle();
    SECTION("A script took the stack while the menu was open")
    {
        p.host.Contents().clear();
        p.host.game.Holders().Changed(chest.form);
    }
    SECTION("A script changes the count between the read and the native call")
    {
        p.host.menus.beforeWrite = [&] { p.host.Contents().clear(); };
    }
    SECTION("The native removal made no progress")
    {
        p.host.menus.refuse = true;
    }
    p.one.Move(HolderActions::Take, 1);
    p.Settle();
    CHECK(p.one.items.bag.empty());
    CHECK(p.one.Contents() == p.host.Contents());
    CHECK(p.host.menus.writes == 0);
}

TEST_CASE("A pending transfer cannot outlive the opener or the holder", "[container-transfer][req:general/once:R4]")
{
    Players p;
    p.host.Contents()[sword] = 2;
    p.one.Open();
    p.Settle();
    p.host.menus.reading = true;
    p.one.Move(HolderActions::Take, 1);
    p.Settle();
    SECTION("A replacement reuses the same form")
    {
        ++p.host.menus.objects.at(chest.form).handle;
    }
    SECTION("The opener died")
    {
        p.host.game.SetPlayer(ben, {second, false});
    }
    SECTION("The opener left")
    {
        p.host.game.Leave(ben);
        p.together = false;
    }
    p.host.menus.reading = false;
    p.Settle();
    CHECK(p.host.Contents().at(sword) == 2);
    CHECK(p.one.items.bag.empty());
}

TEST_CASE("The same request, retransmitted during a reader wait, takes only once",
          "[container-transfer][req:general/once:R1]")
{
    Players p;
    p.host.Contents()[sword] = 3;
    p.one.Open();
    p.Settle();
    p.one.Move(HolderActions::Take, 1);
    p.one.game.UpdateAt(p.now);
    p.one.game.BetweenFrames();
    const auto packets = p.one.game.Outgoing();
    REQUIRE_FALSE(packets.empty());
    for (const auto& packet : packets)
    {
        p.host.game.Bind(ben).Receive(packet.bytes);
        p.host.game.Bind(ben).Receive(packet.bytes);
    }
    p.host.menus.reading = true;
    p.Step();
    CHECK(p.host.game.SavePoint()); // Waiting to start. No part of the move has run.
    REQUIRE(p.one.menus.notices.size() == 1);
    CHECK(p.one.menus.notices.front() == "That selection was already submitted.");
    CHECK(p.host.menus.notices.empty());
    CHECK(p.two.menus.notices.empty());
    CHECK(p.host.menus.writes == 0);
    p.host.menus.reading = false;
    p.host.menus.duringWrite = [&] { p.host.game.BetweenFrames(); };
    p.Settle();
    CHECK(p.host.menus.writes == 1);
    CHECK(p.one.items.bag.at(sword) == 1);
    CHECK(p.host.Contents().at(sword) == 2);
}

TEST_CASE("A player offers no normal use or inventory even when a menu targets the corpse",
          "[activation][container-transfer][req:party/between-players:R4]")
{
    Players p({{sword, 1}});
    const bool dead = GENERATE(false, true);
    auto target = Dressed(second);
    if (dead)
    {
        p.host.game.SetPlayer(ben, {second, false});
        target.state.dead = true;
        target.state.health.current = 0;
    }
    p.one.game.Actors().Report(target);
    p.Settle();
    for (auto* viewer : {&p.host, &p.two})
    {
        const auto& copy = viewer->actors.actors.at(second.actor);
        REQUIRE(copy.state.dead == dead);
        const auto use = DecidePlayerUse(viewer->actors.created.at(second.actor) == CopyKind::Player, copy.state.dead);
        CHECK(use == (dead ? PlayerUse::Drag : PlayerUse::None));

        // A mod can open a menu without going through normal activation.
        const HolderMenu menu{copy.key.form, 92, true};
        viewer->menus.objects[menu.form] = {menu.handle, {}, {{sword, 1}}, true};
        viewer->Open(menu);
        p.Settle();
        viewer->Move(HolderActions::Take, 1, sword, menu);
        p.Settle();
        CHECK(viewer->menus.objects.at(menu.form).items == Bag{{sword, 1}});
        CHECK_FALSE(viewer->items.bag.contains(sword));
    }
    CHECK(p.host.game.HostItems()->CountStack(ben, sword) == 1);
    CHECK(p.two.receipts == 0);
}

TEST_CASE("An NPC's visible equipment follows its owner and the loot menu reads its real gold",
          "[equipment][container-transfer][req:general/same-on-every-game:R4]")
{
    Players p;
    constexpr uint32_t form = 0xFF123456;
    auto guardReport = Dressed(guard);
    guardReport.hands = {.right = sword.base};
    p.host.actors.population = std::vector<NpcObservation>{{form, 91, guardReport}};
    auto worn = sword;
    worn.worn = true;
    p.host.menus.objects[form] = {91, {}, {{worn, 1}, {goldStack, 25}}, true};
    p.Settle();
    auto& copy = p.one.actors.actors.at(NpcSubject(form));
    REQUIRE(copy.hands == guardReport.hands);
    copy.hands.left = ItemId{0x1397E};
    p.Settle();
    CHECK(copy.hands == guardReport.hands);
    p.host.actors.population->front().actor->state.dead = true;
    p.Settle();
    const HolderMenu corpse{p.one.actors.actors.at(NpcSubject(form)).key.form, 92, true};
    p.one.menus.objects[corpse.form] = {corpse.handle, {}, {{worn, 1}}, true};
    p.one.Open(corpse);
    p.Settle();
    CHECK(p.one.menus.objects.at(corpse.form).items == Bag{{worn, 1}, {goldStack, 25}});
    CHECK_FALSE(p.one.items.bag.contains(goldStack));
}

TEST_CASE("Looting a created corpse uses its life and each game's own form",
          "[container-transfer][item-menu][req:general/same-on-every-game:E4][req:features/items:E8]")
{
    Players p;
    constexpr uint32_t form = 0xFF123456;
    auto dead = Dressed(guard);
    dead.state.dead = true;
    p.host.actors.population = std::vector<NpcObservation>{{form, 91, dead}};
    auto worn = sword;
    worn.worn = true;
    p.host.menus.objects[form] = {91, {}, {{worn, 1}}, true};
    p.Settle();
    const auto& key = p.one.actors.actors.at(NpcSubject(form)).key;
    CHECK(DecidePlayerUse(p.one.actors.created.at(NpcSubject(form)) == CopyKind::Player, true) == PlayerUse::Native);
    const HolderMenu corpse{key.form, 92, true};
    p.one.menus.objects[key.form] = {corpse.handle, {}, {{worn, 1}}, true};
    p.one.Open(corpse);
    p.Settle();
    REQUIRE(p.one.menus.objects.at(key.form).items.at(worn) == 1);
    p.one.Move(HolderActions::Take, 1, worn, corpse);
    p.Settle();
    CHECK(p.one.items.bag.at(sword) == 1);
    CHECK_FALSE(p.one.items.bag.contains(worn));
    CHECK(p.host.menus.objects.at(form).items.empty());
    CHECK(p.one.menus.objects.at(key.form).items.empty());
    CHECK(p.one.menus.Hover());
}

TEST_CASE("A corpse's plain visual sword gives way to the real three-dose stack on opening",
          "[items][potions][container-transfer][req:features/items:R2]")
{
    Players p;
    constexpr uint32_t form = 0xff123456;
    auto dead = Dressed(guard);
    dead.state.dead = true;
    dead.hands.right = sword.base;
    p.host.actors.population = std::vector<NpcObservation>{{form, 91, dead}};
    auto worn = CoatedSword();
    worn.worn = true;
    p.host.menus.objects[form] = {91, {}, {{worn, 1}}, true};
    p.Settle();

    const HolderMenu corpse{p.one.actors.actors.at(NpcSubject(form)).key.form, 92, true};
    auto visual = sword;
    visual.worn = true;
    auto& loot = p.one.menus.objects[corpse.form];
    loot = {corpse.handle, {}, {{visual, 1}}, true};
    p.one.Open(corpse);
    p.Settle();
    const auto blade = CoatedSword();
    REQUIRE(loot.items == Bag{{blade, 1}});
    auto stale = blade;
    --stale.poisonCount;
    p.one.Move(HolderActions::Take, 1, stale, corpse);
    p.Settle();
    REQUIRE(p.one.items.bag.empty());
    REQUIRE(p.host.menus.objects.at(form).items == Bag{{worn, 1}});

    p.one.Move(HolderActions::Take, 1, blade, corpse);
    p.Settle();
    CHECK(p.one.items.bag == Bag{{blade, 1}});
    CHECK(p.host.game.HostItems()->CountStack(ben, blade) == 1);
    CHECK(p.host.menus.objects.at(form).items.empty());
    CHECK(loot.items.empty());
}

TEST_CASE("Either player empties a dead bandit's two swords for every open reader",
          "[items-part][container-transfer][req:features/items:R1][req:general/same-on-every-game:R5]")
{
    Players p;
    constexpr uint32_t form = 0xff123456;
    auto bandit = Dressed(guard);
    p.host.actors.population = std::vector<NpcObservation>{{form, 91, bandit}};
    p.Settle();
    p.host.actors.population->front().actor->state.dead = true;
    p.host.menus.objects[form] = {91, {}, {{sword, 2}}, true};
    p.Settle();
    const auto& corpse = p.one.actors.actors.at(NpcSubject(form));
    REQUIRE(corpse.state.dead);
    const HolderMenu replica{corpse.key.form, 92, true};
    const HolderMenu original{form, 91, true};
    p.one.menus.objects[replica.form] = {92, {}, {{sword, 3}}, true};
    p.one.Open(replica);
    p.host.Open(original);
    p.Settle();
    REQUIRE(p.one.menus.objects.at(replica.form).items == Bag{{sword, 2}});
    const bool local = GENERATE(true, false);
    auto& looter = local ? p.host : p.one;
    looter.Move(HolderActions::Take, 2, sword, local ? original : replica);
    p.Settle();
    CHECK(looter.items.bag.at(sword) == 2);
    CHECK(p.host.menus.objects.at(form).items.empty());
    CHECK(p.one.menus.objects.at(replica.form).items.empty());
}

TEST_CASE("A departure inside the native removal keeps exactly the observed quantity",
          "[container-transfer][req:general/once:R4]")
{
    Players p;
    p.host.Contents()[sword] = 4;
    p.one.Open();
    p.Settle();
    p.host.menus.duringWrite = [&] {
        CHECK_FALSE(p.host.game.SavingRecords());
        p.host.game.Leave(ben);
        p.together = false;
    };
    p.one.Move(HolderActions::Take, 2);
    p.one.Move(HolderActions::Take, 2);
    p.Settle();
    CHECK_FALSE(p.host.game.PlayingCharacter(ben));
    const auto saved = p.host.game.SavePoint();
    REQUIRE(saved);
    const auto player = std::ranges::find(saved->characters, second, &Character::body);
    REQUIRE(player != saved->characters.end());
    CHECK(player->bag.at(sword) == 2);
    CHECK(p.host.Contents().at(sword) == 2);
}

TEST_CASE("An arrival reads the current host roll only when opening the chest",
          "[container-transfer][req:general/arriving-later:R1]")
{
    Player host(ana, first);
    REQUIRE(host.game.Join(ana, {first}));
    host.Contents()[sword] = 3;
    host.Open();
    host.game.BetweenFrames();
    host.game.UpdateAt(0);
    host.game.BetweenFrames();
    Player guest(ben, second);
    guest.Contents()[goldStack] = 10;
    REQUIRE(host.game.Join(ben, {second}));
    // The native edit is already visible but the container event hasn't reached the main loop.
    host.Contents()[sword] = 1;
    host.game.BetweenFrames();
    for (auto& packet : host.game.Outgoing())
    {
        CHECK_FALSE(IsContents(packet));
        guest.game.Bind(ana).Receive(std::move(packet.bytes));
    }
    guest.game.UpdateAt(0);
    guest.game.BetweenFrames();
    CHECK(guest.Contents() == Bag{{goldStack, 10}});
    guest.Open();
    guest.game.BetweenFrames();
    for (auto& packet : guest.game.Outgoing())
        host.game.Bind(ben).Receive(std::move(packet.bytes));
    host.game.UpdateAt(0);
    host.game.BetweenFrames();
    for (auto& packet : host.game.Outgoing())
        guest.game.Bind(ana).Receive(std::move(packet.bytes));
    guest.game.UpdateAt(0);
    guest.game.BetweenFrames();
    CHECK(guest.Contents() == Bag{{sword, 1}});
    CHECK(guest.menus.writes == 2);
}

TEST_CASE("Posted menu events keep the host in the same order and a closed menu rejects a late press",
          "[container-transfer][req:features/items:R1][item-menu]")
{
    Players p;
    p.host.Contents()[sword] = 3;
    GameInput inbox;
    inbox.playing = true;
    const HolderInput take{chest, HolderMove{HolderActions::Take, {sword, 1}}};
    inbox.holders.Post({chest});
    inbox.holders.Post(take);
    inbox.holders.Post({});
    inbox.holders.Post(take);
    inbox.Deliver(p.host.game, true);
    p.host.items.reader = true;
    p.host.game.BetweenFrames();
    CHECK(p.host.menus.writes == 0);
    p.Settle();
    CHECK(p.host.game.HostItems()->CountStack(ana, sword) == 0);
    CHECK(p.host.Contents().at(sword) == 3);
    CHECK(p.host.items.bag.empty());
    p.host.items.reader = false;
    inbox.readersFinished = true;
    inbox.Deliver(p.host.game, true);
    p.Settle();
    CHECK(p.host.items.bag.at(sword) == 1);
    CHECK(p.host.game.HostItems()->CountStack(ana, sword) == 1);
    CHECK(p.host.items.adjustments == 0);
    CHECK(p.two.receipts == 0);
    CHECK(p.host.Contents() == Bag{{sword, 2}});
    CHECK(p.host.menus.notices == std::vector<std::string>{"The container changed or closed. Open it again."});
    CHECK(p.one.menus.notices.empty());
    CHECK(p.two.menus.notices.empty());
}

TEST_CASE("The guest's open merchant list follows a host script without a second open",
          "[container-transfer][req:general/same-on-every-game:R2][item-menu]")
{
    Players p;
    constexpr HolderMenu merchant{0x1A67C, 93, true};
    auto named = sword;
    named.name = "Merchant's Blade";
    p.host.actors.population = std::vector<NpcObservation>{{merchant.form, 55, Dressed(guard)}};
    p.host.menus.objects[merchant.form] = {55, {}, {{named, 1}}};
    p.one.menus.objects[merchant.form].handle = merchant.handle;
    p.Settle();
    p.two.menus.objects[merchant.form].handle = 94;
    p.one.Open(merchant);
    p.Settle();
    REQUIRE(p.one.menus.objects.at(merchant.form).items.at(named) == 1);
    REQUIRE(p.one.menus.Hover());
    REQUIRE(p.two.menus.objects.at(merchant.form).items.at(named) == 1);
    p.one.menus.reading = true;
    p.host.menus.objects.at(merchant.form).items.clear();
    GameInput inbox;
    inbox.holderChanges.Post(merchant.form);
    inbox.Deliver(p.host.game, true);
    p.Settle();
    CHECK(p.one.menus.objects.at(merchant.form).items.at(named) == 1);
    p.one.menus.reading = false;
    p.Settle();
    CHECK(p.one.menus.objects.at(merchant.form).items.empty());
    CHECK(p.two.menus.objects.at(merchant.form).items.empty());
    CHECK(p.one.menus.Hover());
}

TEST_CASE("A reader between native lists postpones only the unpaid part of the same take",
          "[container-transfer][req:general/once:R4][item-menu]")
{
    Players p;
    p.host.Contents()[sword] = 3;
    p.one.Open();
    p.two.Open();
    p.Settle();
    p.host.menus.chunk = 1;
    p.host.menus.duringWrite = [&] { p.host.menus.reading = true; };
    p.one.Move(HolderActions::Take, 3);
    p.two.Move(HolderActions::Take, 1);
    p.Settle();
    CHECK(p.one.items.bag.at(sword) == 1);
    CHECK(p.two.items.bag.empty());
    CHECK(p.host.Contents().at(sword) == 2);
    CHECK(p.host.menus.writes == 1);
    CHECK_FALSE(p.host.game.SavePoint());
    const bool refill = GENERATE(false, true);
    if (refill)
    {
        ++p.host.Contents()[sword];
        for (const int32_t expected : {2, 3})
        {
            p.host.menus.reading = false;
            p.Settle();
            CHECK(p.one.items.bag.at(sword) == expected);
            CHECK(p.two.items.bag.empty());
            CHECK(p.host.Contents().at(sword) == 4 - expected);
        }
    }
    p.host.menus.duringWrite = {};
    p.host.menus.reading = false;
    p.Settle();
    CHECK(p.one.items.bag.at(sword) == 3);
    CHECK(p.two.items.bag == (refill ? Bag{{sword, 1}} : Bag{}));
    CHECK(p.host.Contents().empty());
    CHECK(p.host.game.SavePoint());
    p.Settle();
    CHECK(p.host.menus.writes == (refill ? 4 : 3));
}

TEST_CASE("The guest's selected quest list moves once while a matching personal copy stays put",
          "[container-transfer][party-items][req:features/items:E4]")
{
    Players p;
    const StackKey journal{ItemId{0x39654}};
    auto book = journal;
    book.alias = SubjectId{(uint64_t{0x39645} << 32) | 16};
    book.quest = GENERATE(false, true);
    for (auto* player : {&p.host, &p.one, &p.two})
    {
        player->items.holders[book.alias] = SubjectId{chest.form};
        player->items.bound[book.alias] = book;
    }
    p.host.Contents()[journal] = 1;
    p.one.Open();
    p.two.Open();
    p.Settle();
    REQUIRE(p.one.Contents() == Bag{{journal, 1}});

    auto stale = book;
    stale.name = "Another journal";
    p.one.Move(HolderActions::Take, 1, stale);
    p.Settle();
    CHECK(p.host.items.aliasEvents == 0);
    CHECK(p.host.items.holders.at(book.alias) == SubjectId{chest.form});
    CHECK(p.host.menus.writes == 0);

    p.host.items.reader = true;
    p.one.Move(HolderActions::Take, 1, book);
    p.two.Move(HolderActions::Take, 1, book);
    p.Settle();
    CHECK(p.host.items.aliasEvents == 0);
    CHECK(p.host.Contents().at(journal) == 1);
    p.host.items.reader = false;
    p.host.game.Items().ReadersFinished();
    p.Settle();
    REQUIRE(p.one.game.Items().Status()->lastMove);
    CHECK(p.one.game.Items().Status()->lastMove.value_or(AliasMoved{}).finder == ben);
    for (auto* player : {&p.host, &p.one, &p.two})
    {
        CHECK(player->items.aliasEvents == 1);
        CHECK(player->items.bag == Bag{{book, 1}});
        CHECK(player->Contents() == Bag{{journal, 1}});
    }
    CHECK(p.host.menus.writes == 0);
    SECTION("Another action has already taken the original from the host's player")
    {
        p.host.items.bag.clear();
        p.one.Move(HolderActions::Store, 1, book);
        p.Settle();
        CHECK(p.host.items.aliasEvents == 1);
        CHECK_FALSE(p.host.items.holders.at(book.alias) == SubjectId{chest.form});
        CHECK_FALSE(p.one.items.holders.at(book.alias) == SubjectId{chest.form});
        CHECK(p.host.Contents() == Bag{{journal, 1}});
        CHECK(p.one.Contents() == p.host.Contents());
        CHECK_FALSE(p.one.menus.notices.empty());
    }
    SECTION("The guest puts the original away and takes it back")
    {
        p.one.Move(HolderActions::Store, 1, book);
        p.one.Move(HolderActions::Store, 1, book);
        p.Settle();
        for (auto* player : {&p.host, &p.one, &p.two})
        {
            CHECK(player->items.bag.empty());
            CHECK(player->items.aliasEvents == 2);
            CHECK(player->items.holders.at(book.alias) == SubjectId{chest.form});
            CHECK(player->Contents() == Bag{{journal, 1}});
            CHECK(player->menus.Hover());
        }
        p.one.Move(HolderActions::Take, 1, book);
        p.Settle();
        for (auto* player : {&p.host, &p.one, &p.two})
        {
            CHECK(player->items.aliasEvents == 3);
            CHECK(player->items.bag == Bag{{book, 1}});
            CHECK(player->items.marked.contains(book));
            CHECK(player->items.holders.at(book.alias) == SubjectId{0x14});
        }
    }
}

TEST_CASE("A real list from Arvel reaches every player and advances the host journal once",
          "[container-transfer][party-items][req:features/items:E4][req:party/the-partys:R4]")
{
    Players p;
    constexpr uint32_t quest = 0x39645, arvel = 0x39646;
    const bool atHost = GENERATE(false, true);
    const auto base = GENERATE(0x39647u, 0x39654u, 0xabb00u);
    const bool tryTheft = GENERATE(false, true);
    const bool steal = base == 0x39654 && !atHost && tryTheft;
    const uint16_t stage = base == 0x39647 ? 40 : 37;
    StackKey item{ItemId{base}};
    item.alias = SubjectId{(uint64_t{quest} << 32) | 16};
    item.quest = base == 0x39647;
    auto actor = Dressed(guard);
    actor.state.dead = !steal;
    p.host.actors.population = std::vector<NpcObservation>{{arvel, 77, actor}};
    for (auto* side : {&p.host, &p.one, &p.two})
    {
        side->journal.records[quest] = {quest, 1, 30, {10, 30}};
        side->items.holders[item.alias] = SubjectId{arvel};
        side->items.bound[item.alias] = item;
        if (base == 0xabb00)
            side->items.keys.insert(item.base);
        side->menus.objects[arvel] = {77, ItemId{arvel}, {}, true};
    }
    p.host.game.JournalInput()->Changed(quest);
    p.Settle();
    const HolderMenu menu{arvel, 77, true};
    auto& finder = atHost ? p.host : p.one;
    finder.Open(menu);
    p.Settle();
    // Model the quest script listening for the original list reaching PlayerRef (16149).
    int events{};
    p.host.menus.duringWrite = [&] {
        if (p.host.items.holders.at(item.alias) != SubjectId{0x14})
            return;
        ++events;
        p.host.journal.records[quest] = {quest, 1, stage, {10, 30, stage}};
        p.host.game.JournalInput()->Changed(quest);
    };
    finder.Move(steal ? HolderActions::Steal : HolderActions::Take, 1, item, menu);
    p.Settle();
    REQUIRE(events == 1);
    if (steal)
        item.owner = ItemId{arvel};
    for (auto* side : {&p.host, &p.one, &p.two})
    {
        CHECK(side->journal.records.at(quest).stage == stage);
        CHECK(side->items.holders.at(item.alias) == SubjectId{0x14});
        CHECK(side->items.bag == Bag{{item, 1}});
        CHECK(side->items.marked.contains(item));
        CHECK(side->items.aliasEvents == 1);
    }
    for (const auto player : {ana, ben, cy})
        CHECK(p.host.game.HostItems()->CountStack(player, item) == 1);
    if (item.quest && !atHost)
    {
        p.one.Open();
        p.Settle();
        p.one.Move(HolderActions::Store, 1, item);
        p.Settle();
        for (auto* side : {&p.host, &p.one, &p.two})
        {
            CHECK(side->items.holders.at(item.alias) == SubjectId{chest.form});
            CHECK(side->items.bag.empty());
            CHECK(side->items.aliasEvents == 2);
            CHECK(side->journal.records.at(quest).stage == 40);
        }
        CHECK(events == 1);
    }
}

TEST_CASE("The guest keeps both Breezehome keys and the party receives only missing keys",
          "[container-transfer][party-items][req:party/the-partys:R4]")
{
    const StackKey key{ItemId{0x93B08}};
    Players p({{key, 1}});
    p.host.items.keys.insert(key.base);
    p.host.Contents()[key] = 2;
    p.one.Open();
    p.Settle();
    REQUIRE(p.one.items.bag.at(key) == 1);
    p.host.menus.chunk = 1;
    p.host.menus.duringWrite = [&] { p.host.menus.reading = true; };
    p.one.Move(HolderActions::Take, 2, key);
    p.Settle();
    CHECK(p.one.items.bag.at(key) == 2);
    CHECK(p.host.items.bag.at(key) == 1);
    CHECK(p.two.items.bag.at(key) == 1);
    p.host.menus.duringWrite = {};
    p.host.menus.reading = false;
    p.Settle();
    CHECK(p.one.items.bag.at(key) == 3);
    p.one.Move(HolderActions::Store, 1, key);
    p.Settle();
    CHECK(p.one.items.bag.at(key) == 2);
    CHECK(p.host.Contents().at(key) == 1);
    const auto save = p.host.game.SavePoint();
    REQUIRE(save);
    CHECK(save->rewards == std::vector{Gift{key.base, 1, true}});
}

TEST_CASE("Only current chest viewers get changes and the last close stops native reads",
          "[container-transfer][req:features/items:R1]")
{
    Players p;
    p.host.Contents()[sword] = 3;
    p.one.Open();
    p.Settle();
    CHECK(p.one.receipts == 1);
    CHECK(p.two.receipts == 0);
    p.two.Open();
    p.Settle();
    CHECK(p.one.receipts == 1);
    CHECK(p.two.receipts == 1);

    p.one.Open({});
    p.Settle();
    p.host.Contents()[sword] = 2;
    p.host.game.Holders().Changed(chest.form);
    p.Settle();
    CHECK(p.one.receipts == 1);
    CHECK(p.two.receipts == 2);
    CHECK(p.two.Contents() == p.host.Contents());
    p.one.Contents().clear();
    p.one.game.Holders().Changed(chest.form);
    p.Settle();
    CHECK(p.one.Contents().empty());

    p.two.Open({});
    p.Settle();
    const auto reads = p.host.menus.reads;
    p.host.Contents()[sword] = 1;
    p.host.game.Holders().Changed(chest.form);
    p.Settle();
    CHECK(p.host.menus.reads == reads);
    p.one.Open();
    p.Settle();
    CHECK(p.one.Contents() == p.host.Contents());
    CHECK(p.one.receipts == 2);
    CHECK(p.two.receipts == 2);
}

TEST_CASE("Closing before a chest reply prevents it editing this or a replacement chest",
          "[container-transfer][req:general/once:R4]")
{
    Players p;
    p.host.Contents()[sword] = 1;
    GameInput input;
    input.playing = true;
    input.loot = LootWorld::Guest;
    input.OpenHolder({chest});
    input.Deliver(p.one.game, true);
    p.Step();
    p.Step();
    REQUIRE(p.one.receipts == 0);
    SECTION("The player closed before the host's reply reached the game")
    {
        input.OpenHolder({});
        input.Deliver(p.one.game, true);
    }
    SECTION("The reference changed behind the menu")
    {
        ++p.one.menus.objects.at(chest.form).handle;
    }
    p.Settle();
    CHECK_FALSE(input.CanTransfer(chest.handle));
    CHECK_FALSE(input.CanTransfer(chest.handle + 1));
    CHECK(p.one.receipts == 1);
    CHECK(p.one.menus.writes == 0);
    CHECK(p.one.Contents().empty());
}

TEST_CASE("An unmatched actor list blocks a pickpocket attempt until the contents agree",
          "[loot][container-transfer][pickpocket][req:features/items:R1][req:features/crime:R1]")
{
    Players p;
    constexpr uint32_t form = 0x3de8d;
    p.host.actors.population = std::vector<NpcObservation>{{form, 91, Dressed(guard)}};
    p.host.menus.objects[form] = {91, {}, {{sword, 1}}, true};
    p.Settle();
    const HolderMenu pockets{p.one.actors.actors.at(NpcSubject(form)).key.form, 92, true};
    auto& local = p.one.menus.objects[pockets.form];
    local = {pockets.handle, {}, {}, true};
    const int32_t localCount = GENERATE(0, 2);
    if (localCount)
        local.items[sword] = localCount;
    GameInput input;
    input.playing = true;
    input.loot = LootWorld::Guest;
    p.one.menus.refuse = true;
    input.OpenHolder({pockets});
    input.Deliver(p.one.game, true);
    p.Settle();
    REQUIRE_FALSE(input.CanTransfer(pockets.handle)); // 51141 precedes the chance roll and alarm.
    REQUIRE(p.one.menus.mismatches.size() == 1);
    const auto& mismatch = p.one.menus.mismatches.front().second;
    CHECK_FALSE(mismatch.canSubmit);
    CHECK(mismatch.item == sword);
    CHECK(mismatch.missing == 1 - localCount);
    p.one.game.Holders().Changed(pockets.form);
    p.Settle();
    CHECK_FALSE(input.CanTransfer(pockets.handle));
    CHECK(p.one.menus.mismatches.size() == 1);
    CHECK(p.one.menus.notices.size() == 1);
    CHECK(p.two.menus.notices.empty());

    p.one.menus.refuse = false;
    input.OpenHolder({});
    input.OpenHolder({pockets});
    input.Deliver(p.one.game, true);
    p.Settle();
    CHECK(input.CanTransfer(pockets.handle));
    CHECK(local.items == p.host.menus.objects.at(form).items);
}

TEST_CASE("A mismatched chest admits host-checked requests and can still match on the same opening",
          "[loot][container-transfer][item-menu][req:features/items:R1][req:features/items:R2]")
{
    Players p;
    auto extra = CoatedSword();
    extra.owner = ItemId{0x13479};
    p.host.Contents()[sword] = 1;
    p.one.Contents() = {{sword, 1}, {extra, 2}};
    p.one.menus.refuse = true;
    GameInput input;
    input.loot = LootWorld::Guest;
    input.playing = true;
    input.OpenHolder({chest});
    input.Deliver(p.one.game, true);
    for (int frame = 0; frame < 12 && !p.one.receipts; ++frame)
        p.Step();
    REQUIRE(p.one.receipts == 1);
    for (int check = 1; check < 8; ++check)
    {
        REQUIRE_FALSE(input.CanTransfer(chest.handle));
        p.Step();
    }
    REQUIRE(input.CanTransfer(chest.handle));
    CHECK_FALSE(input.CanTransfer(chest.handle + 1));
    REQUIRE(p.one.menus.mismatches.size() == 1);
    const auto& [target, mismatch] = p.one.menus.mismatches.front();
    CHECK(target.handle == chest.handle);
    CHECK(target.form == chest.form);
    CHECK(mismatch.canSubmit);
    CHECK(mismatch.item == extra);
    CHECK(mismatch.missing == -2);
    CHECK(p.one.menus.notices.empty());
    CHECK(p.host.menus.mismatches.empty());
    CHECK(p.two.menus.mismatches.empty());

    const auto reads = p.one.menus.reads;
    p.Settle();
    CHECK(p.one.menus.reads == reads);
    p.one.game.Holders().Changed(chest.form);
    p.Settle();
    CHECK(input.CanTransfer(chest.handle));
    CHECK(p.one.menus.mismatches.size() == 1);
    CHECK(p.one.menus.notices.empty());
    p.one.menus.refuse = false;
    p.one.game.Holders().Changed(chest.form);
    p.Settle();
    CHECK(input.CanTransfer(chest.handle));
    CHECK(p.one.Contents() == p.host.Contents());
    CHECK(p.one.menus.writes == 1);
    CHECK(p.one.receipts == 1);
    input.OpenHolder({});
    CHECK_FALSE(input.CanTransfer(chest.handle));
}

TEST_CASE("A guest sees why the menu selection failed without another player getting the message",
          "[container-transfer][item-menu][req:general/own-game-first:R2]")
{
    Players p;
    p.one.Open();
    p.Settle();
    SECTION("A stack is no longer available")
    {
        p.one.Move(HolderActions::Take, 1);
        p.Settle();
        CHECK(p.one.menus.notices == std::vector<std::string>{"That stack is no longer available."});
    }
    SECTION("A selection names another handle")
    {
        auto other = chest;
        ++other.handle;
        p.one.Move(HolderActions::Take, 1, sword, other);
        p.Settle();
        CHECK(p.one.menus.notices == std::vector<std::string>{"The container changed or closed. Open it again."});
    }
    SECTION("The game could not read the selected list")
    {
        p.one.game.Holders().Use({chest, {}, true});
        p.Settle();
        CHECK(p.one.menus.notices == std::vector<std::string>{"This item cannot be moved."});
    }
    CHECK(p.host.menus.notices.empty());
    CHECK(p.two.menus.notices.empty());
    CHECK(p.host.menus.writes == 0);
}

TEST_CASE("The host moves the actual list between the chest and player in a single native transfer",
          "[container-transfer][req:features/items:E5]")
{
    Players p;
    auto named = sword;
    named.name = "Ash";
    p.host.Contents() = {{sword, 1}, {named, 3}};
    p.host.Open();
    p.host.Move(HolderActions::Take, 2, named);
    p.Settle();
    REQUIRE(p.host.items.bag == Bag{{named, 2}});
    REQUIRE(p.host.menus.transfers == std::vector{HolderActions::Take});
    CHECK(p.host.Contents() == Bag{{sword, 1}, {named, 1}});
    CHECK(p.host.game.HostItems()->CountStack(ana, named) == 2);
    const HolderAction store{true, GENERATE(HolderReason::Container, HolderReason::Teammate)};
    p.host.Move(store, 1, named);
    p.Settle();
    CHECK(p.host.menus.transfers == std::vector{HolderActions::Take, store});
    CHECK(p.host.items.bag == Bag{{named, 1}});
    CHECK(p.host.Contents() == Bag{{sword, 1}, {named, 2}});
    CHECK(p.host.game.HostItems()->CountStack(ana, named) == 1);
    CHECK(p.host.items.adjustments == 0);
}

TEST_CASE("A script can consume or equip the host's stolen item before the transfer returns",
          "[container-transfer][req:general/once:R1]")
{
    Players p;
    const bool consume = GENERATE(true, false);
    const ItemId owner{0x1347B};
    auto stolen = sword;
    stolen.owner = owner;
    auto worn = stolen;
    worn.worn = true;
    p.host.Contents()[sword] = 1;
    p.host.menus.objects.at(chest.form).owner = owner;
    p.host.menus.duringWrite = [&] {
        REQUIRE(p.host.items.bag == Bag{{stolen, 1}});
        p.host.items.bag.clear();
        if (!consume)
            p.host.items.bag[worn] = 1;
        p.host.items.reader = true;
        p.host.game.Items().StackChanged(sword.base);
        p.host.game.BetweenFrames();
    };
    p.host.Open();
    p.host.Move(HolderActions::Steal, 1);
    p.Settle();
    REQUIRE(p.host.menus.transfers == std::vector{HolderActions::Steal});
    CHECK_FALSE(p.host.game.SavePoint());
    p.host.items.reader = false;
    p.host.game.Items().ReadersFinished();
    p.Settle();
    CHECK(p.host.Contents().empty());
    CHECK(p.host.items.adjustments == 0);
    CHECK_FALSE(p.host.items.bag.contains(stolen));
    CHECK(p.host.game.HostItems()->CountStack(ana, stolen) == 0);
    CHECK(p.host.game.HostItems()->CountStack(ana, worn) == (consume ? 0 : 1));
    CHECK(p.host.game.SavePoint());
}

TEST_CASE("A chest transfer during a delayed pickup readback does not report the same item a second time",
          "[container-transfer][stack][req:general/once:R1]")
{
    Players p;
    p.host.Contents()[sword] = 1;
    p.host.Open();
    p.Settle();
    p.host.items.objects[plate] = true;
    p.host.items.stacks[plate] = {sword, 1};
    p.host.items.reenter = [&] { p.host.items.reader = true; };
    p.host.menus.beforeWrite = [&] {
        REQUIRE(p.host.items.reader);
        p.host.items.reader = false;
    };
    REQUIRE(p.host.game.Items().PickUp(plate));
    p.host.Move(HolderActions::Take, 1);
    p.Step(); // The host orders the pickup and submits the menu press.
    p.Step(); // The pickup reader leaves just before the transfer.
    REQUIRE(p.host.items.bag.at(sword) == 2);
    const auto version = p.host.game.HostItems()->RosterVersion();
    p.Settle();
    CHECK(p.host.game.HostItems()->RosterVersion() == version);
    CHECK(p.host.game.HostItems()->CountStack(ana, sword) == 2);
    CHECK(p.host.items.adjustments == 0);
}

namespace
{
constexpr HolderMenu shopkeeper{0x1A67C, 55, true};
const StackKey coins{kGold};

void Shop(Player& aPlayer, std::optional<HolderMove> aMove = {}, int32_t aPrice = 0, int32_t aTill = 10)
{
    const auto handle = aPlayer.menus.objects.at(shopkeeper.form).handle;
    aPlayer.game.Holders().Use(
        {{shopkeeper.form, handle, true}, std::move(aMove), false, BarterPrice{{}, aPrice, aTill}, 16.f});
}

void OpenShops(Players& aGames, const Bag& aStock)
{
    auto& host = aGames.host;
    host.actors.population = std::vector<NpcObservation>{{shopkeeper.form, shopkeeper.handle, Dressed(guard)}};
    host.menus.objects[shopkeeper.form] = {shopkeeper.handle, {}, {{coins, 3}}};
    host.menus.objects[shopkeeper.form].vendorChest = chest.form;
    host.Contents() = aStock;
    host.Contents()[coins] = 7;
    aGames.one.menus.objects[shopkeeper.form].handle = 93;
    aGames.two.menus.objects[shopkeeper.form].handle = 94;
    aGames.one.Contents()[sword] = 99;
    aGames.Settle();
    Shop(host);
    Shop(aGames.one);
    Shop(aGames.two);
    aGames.Settle();
    REQUIRE(aGames.one.Contents() == host.Contents());
    REQUIRE(aGames.two.Contents() == host.Contents());
}
} // namespace

TEST_CASE("A barter hover survives removal from the merchant and its chest",
          "[barter][container-transfer][item-menu][req:features/items:R1]")
{
    Players p;
    auto named = sword;
    named.name = "Merchant's Blade";
    const bool carried = GENERATE(true, false);
    OpenShops(p, {});
    const auto form = carried ? shopkeeper.form : chest.form;
    auto& stock = p.host.menus.objects.at(form).items;
    stock[named] = 1;
    p.host.game.Holders().Changed(form);
    p.Settle();
    auto& waiting = p.one.menus.objects.at(form).items;
    auto& live = p.two.menus.objects.at(form).items;
    REQUIRE(waiting.at(named) == 1);
    REQUIRE(live.at(named) == 1);
    REQUIRE(p.one.menus.Hover());
    p.one.menus.reading = true;
    stock.erase(named);
    GameInput input;
    input.playing = true;
    input.holderChanges.Post(form);
    input.Deliver(p.host.game, true);
    p.Settle();
    CHECK(waiting.at(named) == 1);
    CHECK_FALSE(live.contains(named));
    CHECK(p.two.menus.Hover());
    p.one.menus.reading = false;
    p.Settle();
    CHECK_FALSE(waiting.contains(named));
    CHECK(p.one.menus.Hover());
    CHECK(waiting == stock);
    CHECK(live == stock);
    CHECK(p.one.menus.speech.empty());
}

namespace
{
// Two books of one kind lie in the shop. The keeper's faction owns them, and 13773 lists both without that owner.
constexpr SubjectId book{0xC83E7}, otherBook{0xC83E8};
const StackKey prince{ItemId{0x1ACC7}};

struct ShopFloor : Players
{
    ShopFloor() : Players({{coins, 20}})
    {
        auto owned = prince;
        owned.owner = ItemId{0x9CAF5};
        for (auto* player : {&host, &one, &two})
            for (const auto id : {book, otherBook})
            {
                player->items.objects[id] = true;
                player->items.stacks[id] = {owned, 1};
            }
        host.menus.goods = {book, otherBook};
        OpenShops(*this, {{sword, 1}});
        for (auto* player : {&host, &two})
        {
            Coins(*player) = 20;
            player->game.Items().StackChanged(kGold);
        }
        Settle();
        REQUIRE(host.game.HostItems()->CountStack(cy, coins) == 20);
        REQUIRE(host.game.HostItems()->CountStack(ana, coins) == 20);
    }
    int32_t& Coins(Player& aPlayer)
    {
        return aPlayer.items.bag[coins];
    }
    void Buy(Player& aPlayer, SubjectId aGoods = book, int32_t aTill = 10)
    {
        const auto handle = aPlayer.menus.objects.at(shopkeeper.form).handle;
        aPlayer.game.Holders().Use({{shopkeeper.form, handle, true},
                                    HolderMove{HolderActions::Take, {prince, 1}},
                                    false,
                                    BarterPrice{{}, 15, aTill, aGoods},
                                    16.f});
    }
    int Lying(SubjectId aGoods)
    {
        return int(host.items.objects.at(aGoods)) + one.items.objects.at(aGoods) + two.items.objects.at(aGoods);
    }
};
const std::string stale = "The merchant's stock changed. Choose again.";
} // namespace

TEST_CASE_METHOD(ShopFloor, "A book on the shop's shelf is sold once, paid to the till and is nobody's theft",
                 "[barter][loose][req:general/once:R1][req:party/each-players-own:R4]")
{
    Buy(one);
    Settle();
    CHECK(one.items.bag == Bag{{coins, 5}, {prince, 1}});
    CHECK(host.game.HostItems()->CountStack(ben, prince) == 1);
    CHECK(host.game.HostItems()->CountStack(ben, coins) == 5);
    CHECK(Lying(book) == 0);
    CHECK(Lying(otherBook) == 3);
    CHECK(host.Contents() == Bag{{coins, 22}, {sword, 1}});
    CHECK(one.menus.speech == std::vector<float>{16});
    CHECK(one.menus.notices.empty());

    // The same press again names a reference that is gone.
    Buy(one, book, 25);
    Settle();
    CHECK(one.items.bag == Bag{{coins, 5}, {prince, 1}});
    CHECK(host.Contents() == Bag{{coins, 22}, {sword, 1}});
    CHECK(Lying(otherBook) == 3);
}

TEST_CASE_METHOD(ShopFloor, "A paid book is in the buyer's bag while the shop is still open, and once after it closes",
                 "[barter][loose][req:general/once:R1]")
{
    auto& buyer = GENERATE(0, 1) ? host : one;
    const auto player = &buyer == &host ? ana : ben;
    buyer.items.menu = OpenBag::Barter;
    Buy(buyer);
    Settle();
    const Bag paid{{coins, 5}, {prince, 1}};
    CHECK(buyer.items.bag == paid);
    CHECK(Lying(book) == 0);
    CHECK(host.game.HostItems()->CountStack(player, prince) == 1);
    CHECK(host.game.HostItems()->CountStack(player, coins) == 5);
    buyer.items.menu = OpenBag::None;
    buyer.game.Items().ReadersFinished();
    Settle();
    CHECK(buyer.items.bag == paid);
    CHECK(buyer.items.pickups.size() == 1);
    CHECK(host.game.HostItems()->CountStack(player, prince) == 1);
    CHECK(host.Contents() == Bag{{coins, 22}, {sword, 1}});
    CHECK(Lying(otherBook) == 3);
}

TEST_CASE_METHOD(ShopFloor, "A paid book waits for any other item menu and then arrives once",
                 "[barter][loose][req:general/once:R1]")
{
    Buy(one);
    one.items.menu = OpenBag::Other;
    Settle();
    CHECK_FALSE(one.items.bag.contains(prince));
    CHECK(one.items.pickups.empty());
    CHECK(one.items.objects.at(book));
    one.items.menu = OpenBag::None;
    one.game.Items().ReadersFinished();
    Settle();
    CHECK(one.items.bag == Bag{{coins, 5}, {prince, 1}});
    CHECK(one.items.pickups.size() == 1);
    CHECK(Lying(book) == 0);
}

TEST_CASE_METHOD(ShopFloor, "Another chest's roll that arrives while a shop is open leaves its stock alone",
                 "[barter][container-transfer][req:features/items:E1][req:general/same-on-every-game:R5]")
{
    constexpr HolderMenu barrel{0x1A002, 72};
    for (auto* player : {&host, &one, &two})
        player->menus.objects[barrel.form].handle = barrel.handle;
    const auto stock = host.Contents();
    REQUIRE(one.Contents() == stock);
    host.menus.objects.at(barrel.form).items = {{prince, 2}};
    host.game.Holders().Rolled(barrel.form);
    Settle();
    CHECK(host.Contents() == stock);
    CHECK(one.Contents() == stock);
    CHECK(two.Contents() == stock);
    CHECK(one.menus.objects.at(barrel.form).items == Bag{{prince, 2}});
}

TEST_CASE_METHOD(ShopFloor, "An ordinary pickup still waits for the open shop to close",
                 "[barter][loose][req:general/once:R1]")
{
    constexpr SubjectId cup{0x4040};
    const StackKey cheap{ItemId{0x15C7}};
    for (auto* player : {&host, &one, &two})
    {
        player->items.objects[cup] = true;
        player->items.stacks[cup] = {cheap, 1};
    }
    REQUIRE(one.game.Items().PickUp(cup));
    one.items.menu = OpenBag::Barter;
    Settle();
    CHECK_FALSE(one.items.bag.contains(cheap));
    CHECK(one.items.pickups.empty());
    one.items.menu = OpenBag::None;
    one.game.Items().ReadersFinished();
    Settle();
    CHECK(one.items.bag.at(cheap) == 1);
    CHECK(one.items.pickups.size() == 1);
    CHECK(Lying(cup) == 0);
}

TEST_CASE_METHOD(ShopFloor, "Two guests press Buy on one book and only the first pays and gets it",
                 "[barter][loose][req:general/own-game-first:R4]")
{
    Buy(one);
    Buy(two);
    Settle();
    CHECK(one.items.bag.contains(prince) != two.items.bag.contains(prince));
    CHECK(Coins(one) + Coins(two) == 25);
    CHECK(Lying(book) == 0);
    CHECK(Lying(otherBook) == 3);
    CHECK(host.Contents().at(coins) == 22);
    CHECK(one.menus.notices.size() + two.menus.notices.size() == 1);
}

TEST_CASE_METHOD(ShopFloor, "A buyer whose own game lost the paid book still receives it once",
                 "[barter][loose][req:general/once:R1]")
{
    one.items.objects.at(book) = false;
    Buy(one);
    Settle();
    CHECK(one.items.bag == Bag{{coins, 5}, {prince, 1}});
    CHECK(host.game.HostItems()->CountStack(ben, prince) == 1);
    CHECK(host.game.HostItems()->CountStack(ben, coins) == 5);
    CHECK(Lying(book) == 0);
    CHECK(Lying(otherBook) == 3);
}

TEST_CASE_METHOD(ShopFloor, "A book that vanishes while the till is paid gives the gold back",
                 "[barter][loose][req:general/own-game-first:R2]")
{
    const auto stock = host.Contents();
    int payments{};
    host.menus.beforeWrite = [&] {
        ++payments;
        host.items.objects.at(book) = false;
    };
    Buy(one);
    Settle();
    CHECK(payments == 2); // paid in, then taken back out
    CHECK(host.Contents() == stock);
    CHECK(one.items.bag == Bag{{coins, 20}});
    CHECK(host.game.HostItems()->CountStack(ben, coins) == 20);
    CHECK(host.game.HostItems()->CountStack(ben, prince) == 0);
    CHECK(Lying(otherBook) == 3);
    CHECK(one.menus.notices.size() == 1);
    CHECK(one.menus.speech.empty());
}

TEST_CASE_METHOD(ShopFloor, "A book that stops being for sale while the till is paid stays on the shelf",
                 "[barter][loose][req:general/own-game-first:R2]")
{
    const auto stock = host.Contents();
    for (auto* player : {&host, &one, &two})
        player->items.leveled.insert(book);
    SECTION("the keeper's faction no longer sells it")
    {
        host.menus.beforeWrite = [&] { host.menus.goods.erase(book); };
    }
    SECTION("the host takes it in its hand")
    {
        host.menus.beforeWrite = [&] { host.items.held = book; };
    }
    SECTION("its roll changes")
    {
        host.menus.beforeWrite = [&] { host.items.stacks.at(book).item.base = ItemId{0x1AFD9}; };
    }
    Buy(one);
    Settle();
    CHECK(Lying(book) == 3);
    CHECK(Lying(otherBook) == 3);
    CHECK(host.Contents() == stock);
    CHECK(one.items.bag == Bag{{coins, 20}});
    CHECK(host.game.HostItems()->CountStack(ben, coins) == 20);
    CHECK(one.menus.notices.size() == 1);
    CHECK(one.menus.speech.empty());
    // The refused sale is the whole answer. A pickup's refusal could send the buyer back for it as a thief.
    CHECK_FALSE(one.game.Items().Status()->refusal);
    CHECK(one.items.pickupAttempts == 0);
}

TEST_CASE_METHOD(ShopFloor, "A refused purchase from the shelf leaves the book, the gold and the till alone",
                 "[barter][loose][req:general/own-game-first:R2]")
{
    auto till = 10;
    SECTION("the quoted till is old")
    {
        till = 9;
    }
    SECTION("the keeper's faction does not sell it")
    {
        host.menus.goods.erase(book);
    }
    SECTION("the host's book is gone")
    {
        host.items.objects.at(book) = false;
    }
    SECTION("the till cannot take the gold")
    {
        host.menus.refuse = true;
    }
    const auto stock = host.Contents();
    const auto lying = Lying(book);
    Buy(one, book, till);
    Settle();
    CHECK(one.items.bag == Bag{{coins, 20}});
    CHECK(host.game.HostItems()->CountStack(ben, coins) == 20);
    CHECK(host.game.HostItems()->CountStack(ben, prince) == 0);
    CHECK(host.Contents() == stock);
    CHECK(Lying(book) == lying);
    CHECK(Lying(otherBook) == 3);
    CHECK(one.menus.notices.size() == 1);
    CHECK(one.menus.speech.empty());
}

TEST_CASE("The merchant buys the exact named stack and pays only the seller from both holders",
          "[barter][item-menu][req:party/each-players-own:R4][req:features/items:R2]")
{
    auto named = sword;
    named.name = "Ash";
    named.health = 1.4f;
    named.effects = {{ItemId{31}, 7, 1, 3, 0.4f}};
    named.weapon = true;
    Players p({{named, 3}});
    OpenShops(p, {{sword, 1}});
    p.two.menus.reading = true;
    Shop(p.one, HolderMove{HolderActions::Store, {named, 2}}, 4);
    p.Settle();
    CHECK(p.one.items.bag.at(coins) == 8);
    CHECK(p.one.items.bag.at(named) == 1);
    CHECK(p.host.Contents() == Bag{{sword, 1}, {named, 2}, {coins, 2}});
    CHECK(p.host.menus.objects.at(shopkeeper.form).items.empty());
    CHECK(p.host.items.bag.empty());
    CHECK(p.two.items.bag.empty());
    CHECK_FALSE(p.two.Contents().contains(named));
    CHECK(p.one.menus.speech == std::vector<float>{16});
    p.two.menus.reading = false;
    p.Settle();
    CHECK(p.two.Contents() == p.host.Contents());
    CHECK(p.two.menus.Hover());

    Shop(p.one, HolderMove{HolderActions::Take, {named, 1}}, 7, 2);
    p.one.game.Holders().Use({}); // Closing after submitting still earns the buyer's Speech.
    p.Settle();
    CHECK(p.one.items.bag.at(coins) == 1);
    CHECK(p.one.items.bag.at(named) == 2);
    CHECK(p.host.Contents().at(named) == 1);
    CHECK(p.two.Contents() == p.host.Contents());
    CHECK(p.one.menus.speech.size() == 2);
    CHECK(p.host.menus.speech.empty());
}

TEST_CASE("A guest sells a bound sword and buys the original back from its actual holder",
          "[barter][party-items][req:party/the-partys:R4][req:party/each-players-own:R4]")
{
    Players p;
    auto blade = sword;
    blade.alias = SubjectId{(uint64_t{0x39645} << 32) | 11};
    blade.name = "Ash";
    blade.health = 1.25f;
    for (auto* side : {&p.host, &p.one, &p.two})
    {
        side->items.holders[blade.alias] = SubjectId{chest.form};
        side->items.bound[blade.alias] = blade;
    }
    p.one.Open();
    p.Settle();
    p.one.Move(HolderActions::Take, 1, blade);
    p.Settle();
    for (const auto player : {ana, ben, cy})
        REQUIRE(p.host.game.HostItems()->CountStack(player, blade) == 1);
    OpenShops(p, {{sword, 1}});
    const bool vendorChest = GENERATE(true, false);
    if (!vendorChest)
    {
        auto& merchant = p.host.menus.objects.at(shopkeeper.form);
        merchant.vendorChest = 0;
        merchant.items[coins] = 10;
        Shop(p.host);
        Shop(p.one);
        Shop(p.two);
        p.Settle();
    }
    const auto destination = SubjectId{vendorChest ? chest.form : shopkeeper.form};
    const HolderMove sell{HolderActions::Store, {blade, 1}};
    const HolderMove buy{HolderActions::Take, {blade, 1}};
    SECTION("A stale native list after withdrawing gold returns the till")
    {
        p.host.menus.refuseBinding = true;
        Shop(p.one, sell, 8);
        p.Settle();
        CHECK(p.one.menus.speech.empty());
        CHECK_FALSE(p.one.menus.notices.empty());
        CHECK_FALSE(p.one.items.bag.contains(coins));
        CHECK(p.host.menus.objects.at(shopkeeper.form).items.at(coins) == (vendorChest ? 3 : 10));
        CHECK(p.host.Contents().at(coins) == 7);
        for (auto* side : {&p.host, &p.one, &p.two})
        {
            CHECK(side->items.aliasEvents == 1);
            CHECK(side->items.bag.at(blade) == 1);
        }
    }
    SECTION("The other shopper's hover delays that game's move, then buyback follows in order")
    {
        p.two.menus.reading = true;
        Shop(p.one, sell, 8);
        Shop(p.one, sell, 8);
        p.Settle();
        CHECK(p.one.items.bag == Bag{{coins, 8}});
        CHECK(p.one.menus.speech == std::vector<float>{16});
        CHECK(p.two.items.bag.at(blade) == 1);
        p.two.menus.reading = false;
        p.Settle();
        for (auto* side : {&p.host, &p.one, &p.two})
        {
            CHECK_FALSE(side->items.bag.contains(blade));
            CHECK(side->items.holders.at(blade.alias) == destination);
            CHECK(side->items.aliasEvents == 2);
            CHECK(side->menus.Hover());
        }
        for (const auto player : {ana, ben, cy})
            CHECK(p.host.game.HostItems()->CountStack(player, blade) == 0);
        Shop(p.one, buy, 7, 2);
        p.one.game.Holders().Use({});
        p.Settle();
        for (auto* side : {&p.host, &p.one, &p.two})
        {
            CHECK(side->items.holders.at(blade.alias) == SubjectId{0x14});
            CHECK(side->items.aliasEvents == 3);
            CHECK(side->items.bag.at(blade) == 1);
        }
        for (const auto player : {ana, ben, cy})
            CHECK(p.host.game.HostItems()->CountStack(player, blade) == 1);
        CHECK(p.one.items.bag.at(coins) == 1);
        CHECK(p.host.Contents().at(sword) == 1);
        CHECK(p.host.items.bag == Bag{{blade, 1}});
        CHECK(p.two.items.bag == Bag{{blade, 1}});
        CHECK(p.one.menus.speech == std::vector<float>{16, 16});
        CHECK(p.host.menus.speech.empty());
        CHECK(p.two.menus.speech.empty());
    }
}

TEST_CASE("Guests and the host race for one merchant item while a reader delays the original press",
          "[barter][req:general/own-game-first:R4]")
{
    Players p({{coins, 10}});
    p.host.items.bag[coins] = 12;
    p.host.game.Items().StackChanged(kGold);
    OpenShops(p, {{sword, 1}});
    const HolderMove buy{HolderActions::Take, {sword, 1}};
    p.host.menus.reading = true;
    Shop(p.one, buy, 7);
    p.Step();
    p.Step();
    Shop(p.host, buy, 5);
    p.Settle();
    REQUIRE(p.host.Contents().contains(sword));
    p.host.menus.reading = false;
    p.Settle();
    CHECK(p.one.items.bag.at(sword) == 1);
    CHECK(p.one.items.bag.at(coins) == 3);
    CHECK(p.host.items.bag == Bag{{coins, 12}});
    CHECK(p.host.Contents() == Bag{{coins, 14}});
    CHECK(p.two.Contents() == p.host.Contents());
    CHECK(p.host.menus.notices.size() == 1);
    CHECK(p.host.menus.speech.empty());
}

TEST_CASE("Two seven-gold barter presses spend once and only the buyer sees the refusals",
          "[barter][item-menu][req:party/each-players-own:R4][req:general/own-game-first:R2]")
{
    Players p({{coins, 10}});
    OpenShops(p, {{sword, 2}});
    const auto handle = p.one.menus.objects.at(shopkeeper.form).handle;
    HolderInput buy{{shopkeeper.form, handle, true}, HolderMove{HolderActions::Take, {sword, 1}}, false,
                    BarterPrice{{}, 7, 10}, 16.f};
    GameInput input;
    input.playing = true;
    input.holders.Post(buy);
    input.holders.Post(buy);
    input.Deliver(p.one.game, true);
    p.Settle();
    CHECK(p.one.items.bag == Bag{{coins, 3}, {sword, 1}});
    CHECK(p.host.Contents() == Bag{{coins, 14}, {sword, 1}});
    CHECK(p.one.Contents() == p.host.Contents());
    CHECK(p.two.Contents() == p.host.Contents());
    REQUIRE(p.one.menus.notices == std::vector<std::string>{"The merchant's stock changed. Choose again."});

    // The refreshed menu still has a sword and now shows 3 carried and 14 stored gold.
    const auto writes = p.host.menus.writes;
    buy.barter->till = 17;
    input.holders.Post(buy);
    input.Deliver(p.one.game, true);
    p.Settle();
    REQUIRE(p.one.menus.notices.size() == 2);
    CHECK(p.one.menus.notices.back() == "You no longer have enough gold or items.");
    CHECK(p.host.menus.writes == writes);
    CHECK(p.host.game.HostItems()->CountStack(ben, coins) == 3);
    CHECK(p.host.game.HostItems()->CountStack(ben, sword) == 1);
    CHECK(p.one.menus.speech == std::vector<float>{16});
    CHECK(p.host.menus.notices.empty());
    CHECK(p.two.menus.notices.empty());
}

TEST_CASE("Merchant stock is re-read before charging and a short native exchange is returned",
          "[barter][req:general/once:R4]")
{
    Players p({{coins, 20}});
    OpenShops(p, {{sword, 2}});
    SECTION("a script changes the till before an old press reaches the host")
    {
        p.host.Contents()[coins] = 5;
    }
    SECTION("the reader arrives between the goods and gold")
    {
        p.host.menus.duringWrite = [&] { p.host.menus.reading = true; };
    }
    Shop(p.one, HolderMove{HolderActions::Take, {sword, 2}}, 7);
    p.Settle();
    p.host.menus.duringWrite = {};
    p.host.menus.reading = false;
    p.Settle();
    CHECK(p.host.Contents().at(sword) == 2);
    CHECK(p.one.items.bag == Bag{{coins, 20}});
    CHECK(p.one.Contents() == p.host.Contents());
    CHECK(p.one.menus.notices.size() == 1);
    CHECK(p.one.menus.speech.empty());
}

TEST_CASE("A guest's training debits the student's purse once and reaches the trainer across a reader",
          "[training][req:party/each-players-own:R4]")
{
    Players p({{coins, 30}});
    OpenShops(p, {});
    p.one.game.Holders().Use({});
    p.Settle();
    // 52667 already paid and taught the student. The container event and the payment meet in one frame.
    p.one.items.bag[coins] = 19;
    p.one.menus.objects.at(shopkeeper.form).items[coins] += 11;
    GameInput input;
    input.playing = true;
    input.tuition.Post({{shopkeeper.form, 93, true}, 11});
    input.changed.Post(kGold);
    input.Deliver(p.one.game, true);
    p.host.menus.reading = true;
    p.Settle();
    CHECK(p.host.game.HostItems()->CountStack(ben, coins) == 19);
    CHECK(p.host.menus.objects.at(shopkeeper.form).items.at(coins) == 3);
    p.host.menus.reading = false;
    p.Settle();
    CHECK(p.host.menus.objects.at(shopkeeper.form).items.at(coins) == 14);
    CHECK(p.two.menus.objects.at(shopkeeper.form).items.at(coins) == 14);
    CHECK(p.one.items.bag.at(coins) == 19);
    CHECK(p.host.items.bag.empty());
    CHECK(p.one.menus.speech.empty());
}

TEST_CASE("A gift menu gives the named list and takes a gift without opening a container",
          "[gifts][gift-menu][req:features/items:R2][req:features/dialogue:R5]")
{
    auto item = sword;
    item.name = "Keepsake";
    Players p({{item, 1}});
    OpenShops(p, {});
    p.one.game.Holders().Use({});
    p.two.game.Holders().Use({});
    p.Settle();
    const auto vm = p.host.game.ScriptInput();
    const ScriptCause give{world, {{}, {}, ben, second}};
    REQUIRE(vm->WaitForGift({77, 401, 12}, give, shopkeeper.form, {.giving = true}) == ScriptPost::Queued);
    p.Settle();
    REQUIRE(p.one.menus.gift);
    p.one.Move(HolderActions::Give, 1, item, {shopkeeper.form, 93, true});
    p.one.menus.gift = false;
    p.Settle();
    CHECK(p.host.game.HostItems()->CountStack(ben, item) == 0);
    CHECK(p.host.menus.objects.at(shopkeeper.form).items.at(item) == 1);
    const ScriptCause receive{world, {{}, {}, cy, thirdBody}};
    REQUIRE(vm->WaitForGift({78, 402, 12}, receive, shopkeeper.form, {}) == ScriptPost::Queued);
    p.Settle();
    REQUIRE(p.two.menus.gift);
    p.two.Move(HolderActions::Receive, 1, item, {shopkeeper.form, 94, true});
    p.two.menus.gift = false;
    p.Settle();
    CHECK(p.two.items.bag.at(item) == 1);
    CHECK_FALSE(p.host.menus.objects.at(shopkeeper.form).items.contains(item));
}

TEST_CASE("A guest stores two brewed potions and a poisoned blade. Recipes survive the chest and another owner",
          "[potions][container-transfer][req:features/items:R2]")
{
    StackKey potion{kBrewed};
    potion.mixture = Mixture{false, {{ItemId{0x3eaf3}, 25, 0, 60, 30}}};
    auto other = potion;
    other.mixture->effects.front().magnitude = 30;
    const auto blade = CoatedSword();
    Players p;
    p.one.items.bag = {{potion, 2}, {other, 1}, {blade, 1}};
    p.one.game.Items().StackChanged(kBrewed);
    p.one.game.Items().StackChanged(blade.base);
    p.one.Open();
    p.two.Open();
    p.Settle();
    REQUIRE(p.host.game.HostItems()->CountStack(ben, blade) == 1);
    p.one.Move(HolderActions::Store, 2, potion);
    p.one.Move(HolderActions::Store, 1, blade);
    p.Settle();
    REQUIRE(p.two.Contents() == Bag{{potion, 2}, {blade, 1}});
    REQUIRE(p.host.Contents() == p.two.Contents());
    REQUIRE(p.one.items.CountStack(potion) == 0);
    REQUIRE(p.host.game.HostItems()->CountStack(ben, blade) == 0);
    SECTION("The other guest takes one potion and the coated blade")
    {
        p.two.Move(HolderActions::Take, 1, potion);
        p.two.Move(HolderActions::Take, 1, blade);
        p.Settle();
        CHECK(p.two.items.bag.at(potion) == 1);
        CHECK(p.two.items.bag.at(blade) == 1);
        CHECK(p.host.game.HostItems()->CountStack(cy, blade) == 1);
        CHECK(p.host.Contents() == Bag{{potion, 1}});
    }
    SECTION("The host takes both doses with their original effects")
    {
        p.host.Open();
        p.Settle();
        p.host.Move(HolderActions::Take, 2, potion);
        p.Settle();
        CHECK(p.host.items.bag == Bag{{potion, 2}});
        CHECK(p.host.game.HostItems()->CountStack(ana, potion) == 2);
        CHECK(p.host.Contents() == Bag{{blade, 1}});
        CHECK(p.one.Contents() == p.host.Contents());
        CHECK(p.two.Contents() == p.host.Contents());
    }
    CHECK(p.host.game.HostItems()->CountStack(ben, other) == 1);
    CHECK(p.host.game.HostItems()->CountStack(ben, potion) == 0);
}

TEST_CASE("A lesson paid from two lists keeps both legs and does not debit the plain purse twice",
          "[training][req:party/each-players-own:R4]")
{
    auto marked = coins;
    marked.owner = ItemId{51};
    Players p({{coins, 4}, {marked, 9}});
    OpenShops(p, {});
    p.one.game.Holders().Use({});
    p.Settle();
    p.one.items.bag.erase(coins);
    p.one.items.bag[marked] = 2;
    p.one.game.Trained({{shopkeeper.form, 93, true}, 11});
    p.one.game.Items().StackChanged(kGold);
    p.Settle();
    CHECK(p.host.game.HostItems()->CountStack(ben, coins) == 0);
    CHECK(p.host.game.HostItems()->CountStack(ben, marked) == 2);
    const auto& trainer = p.host.menus.objects.at(shopkeeper.form).items;
    CHECK(trainer.at(coins) == 7);
    CHECK(trainer.at(marked) == 7);
    CHECK(p.one.items.bag.at(marked) == 2);
}

TEST_CASE("A refused sale owes the till its gold even when the seller leaves and the merchant disappears",
          "[barter][req:features/items:R2]")
{
    Players p({{sword, 1}});
    OpenShops(p, {});
    auto& menus = p.host.menus;
    REQUIRE(p.host.game.SavePoint());
    // Withdraw three coins from the merchant, then encounter a reader before touching the chest.
    menus.duringWrite = [&] { menus.reading = true; };
    Shop(p.one, HolderMove{HolderActions::Store, {sword, 1}}, 5);
    p.Settle();
    REQUIRE(menus.objects.at(shopkeeper.form).items.empty());
    CHECK_FALSE(p.host.game.SavePoint());
    REQUIRE(p.one.items.bag == Bag{{sword, 1}});
    p.together = false;
    p.host.game.Leave(ben);
    auto seller = menus.objects.at(shopkeeper.form);
    menus.objects.erase(shopkeeper.form);
    menus.duringWrite = {};
    menus.reading = false;
    p.Settle();
    REQUIRE_FALSE(p.host.game.SavePoint());
    REQUIRE(menus.exhausted.empty());

    SECTION("the same handle becomes available")
    {
        menus.objects.emplace(shopkeeper.form, seller);
        p.Settle();
        CHECK(menus.objects.at(shopkeeper.form).items == Bag{{coins, 3}});
        CHECK(menus.writes == 2);
        CHECK(menus.exhausted.empty());
    }
    SECTION("a replacement must not receive the debt or stall saving forever")
    {
        seller.handle++;
        menus.objects.emplace(shopkeeper.form, seller);
        for (int i = 0; i < 150; ++i)
            p.Step();
        CHECK(menus.objects.at(shopkeeper.form).items.empty());
        CHECK(menus.writes == 1);
        CHECK(menus.exhausted == std::vector{ProviderWork::StockReturn});
    }
    SECTION("a script already changed this same list")
    {
        seller.items[coins] = 2;
        menus.objects.emplace(shopkeeper.form, seller);
        p.Settle();
        CHECK(menus.objects.at(shopkeeper.form).items == Bag{{coins, 2}});
        CHECK(menus.writes == 1);
    }
    CHECK(p.host.game.SavePoint());
    CHECK(p.host.Contents() == Bag{{coins, 7}});
}

TEST_CASE("Training waits for the same provider, never pays a replacement and never repeats a submitted list",
          "[training][req:features/items:E9]")
{
    Players p({{coins, 30}});
    OpenShops(p, {});
    p.one.game.Holders().Use({});
    p.Settle();
    auto& menus = p.host.menus;
    auto trainer = menus.objects.at(shopkeeper.form);
    menus.objects.erase(shopkeeper.form);
    p.one.items.bag[coins] = 19;
    p.one.game.Trained({{shopkeeper.form, 93, true}, 11});
    p.Settle();
    REQUIRE(p.host.game.HostItems()->CountStack(ben, coins) == 19);
    CHECK_FALSE(p.host.game.SavePoint());
    p.together = false;
    p.host.game.Leave(ben);
    SECTION("an absent trainer is reported exactly once when the deposit expires")
    {
        menus.reading = true;
        for (int i = 0; i < 150; ++i)
            p.Step();
        CHECK(menus.exhausted.empty());
        CHECK_FALSE(p.host.game.SavePoint());
        menus.reading = false;
        for (int i = 0; i < 150; ++i)
            p.Step();
        CHECK(menus.exhausted == std::vector{ProviderWork::TrainingDeposit});
        CHECK(menus.writes == 0);
    }
    SECTION("the trainer returns, accepts four coins at a time and immediately spends the first two")
    {
        menus.chunk = 4;
        menus.objects.emplace(shopkeeper.form, trainer);
        menus.duringWrite = [&] {
            if (menus.writes == 1)
            {
                menus.objects.at(shopkeeper.form).items.at(coins) -= 2;
                menus.reading = true;
            }
        };
        p.Settle();
        REQUIRE(menus.writes == 1);
        CHECK_FALSE(p.host.game.SavePoint());
        menus.reading = false;
        p.Settle();
        CHECK(menus.writes == 3);
        CHECK(menus.exhausted.empty());
        CHECK(menus.objects.at(shopkeeper.form).items.at(coins) == 12);
    }
    SECTION("a new actor takes the old form")
    {
        trainer.handle = 123;
        menus.objects.emplace(shopkeeper.form, trainer);
        p.host.actors.population = std::vector<NpcObservation>{{shopkeeper.form, 123, Dressed(guard)}};
        p.Settle();
        CHECK(menus.writes == 0);
        CHECK(menus.objects.at(shopkeeper.form).items.at(coins) == 3);
    }
    CHECK(p.host.game.SavePoint());
}

TEST_CASE("A vendor chest still untouched after restock rolls on the first barter open",
          "[barter][container-transfer][req:features/items:E1]")
{
    Players p;
    p.host.menus.untouched = chest.form;
    // 24495 need not reset a faction already stamped today. Its chest can still lack changes.
    OpenShops(p, {{sword, 2}});
    REQUIRE(p.host.menus.untouched == 0);
    CHECK(p.one.Contents().at(sword) == 2);
    CHECK(p.two.Contents().at(sword) == 2);
}

TEST_CASE("A guest opening after the vendor's reset updates the other shopper without another stock roll",
          "[barter][req:features/items:R2]")
{
    Players p;
    OpenShops(p, {{sword, 1}});
    p.two.game.Holders().Use({});
    p.Settle();
    int opens{};
    p.host.menus.restock = [&] {
        ++opens;
        // A reset can replace the contents without an individual item transfer event.
        p.host.Contents()[sword] = 4;
    };
    Shop(p.two);
    p.Settle();
    CHECK(opens == 1);
    CHECK(p.one.Contents() == p.host.Contents());
    CHECK(p.two.Contents() == p.host.Contents());
    CHECK(p.one.Contents().at(sword) == 4);
}

TEST_CASE("A retired merchant cannot edit its old chest when a menu reader releases", "[barter][req:features/items:R2]")
{
    Players p;
    OpenShops(p, {{sword, 1}});
    p.one.menus.reading = true;
    p.host.Contents()[sword] = 4;
    p.host.game.Holders().Changed(chest.form);
    p.Settle();
    REQUIRE(p.one.Contents().at(sword) == 1);
    REQUIRE(p.two.Contents().at(sword) == 4);
    p.host.actors.population = std::vector<NpcObservation>{};
    p.Settle();
    const auto writes = p.one.menus.writes;
    p.one.menus.reading = false;
    p.Settle();
    CHECK(p.one.menus.writes == writes);
    CHECK(p.one.Contents().at(sword) == 1);
}

TEST_CASE("A script handing a guest's mixed stacks to another guest credits the two bags exactly once",
          "[script-items][req:party/each-players-own:R3]")
{
    auto etched = sword;
    etched.name = "Etched";
    etched.health = 1.25f;
    Players p({{sword, 1}, {etched, 2}});
    p.one.actors.player = Dressed(second);
    p.two.actors.player = Dressed(thirdBody);
    p.Settle();
    const auto from = p.host.actors.actors.at(second.actor).key.form;
    const auto to = p.host.actors.actors.at(thirdBody.actor).key.form;
    const auto vm = p.host.game.ScriptInput();
    const auto call = vm->Native(11, 0).Plan({{"ObjectReference", "RemoveItem"}, from, static_cast<uint32_t>(sword.base), to});
    REQUIRE(call.items);
    vm->Queue(7, DelayedScript{11, call.cause, false, {}, false, call.items});
    p.Settle();
    const auto job = vm->Run(7, 11);
    REQUIRE(job);
    vm->CompleteItem(*job, {sword.base, 3, from, to});
    p.Settle();
    CHECK(p.one.items.CountStack(sword) == 0);
    CHECK(p.one.items.CountStack(etched) == 0);
    CHECK(p.two.items.bag == Bag{{sword, 1}, {etched, 2}});
    CHECK(p.host.items.bag.empty());
    CHECK(p.host.menus.writes == 0);
    CHECK(p.host.game.HostItems()->CountStack(ben, etched) == 0);
    CHECK(p.host.game.HostItems()->CountStack(cy, etched) == 2);
}

TEST_CASE("Guests taking gold and the host storing sweet rolls change every open chest once",
          "[world][container-transfer][req:features/items:R1][req:general/once:R1]")
{
    Players p;
    const StackKey sweet{ItemId{0x64b3d}};
    p.host.items.bag[sweet] = 2;
    p.host.game.Items().StackChanged(sweet.base);
    p.host.Contents()[goldStack] = 50;
    p.one.Open();
    p.two.Open();
    p.host.Open();
    p.Settle();
    REQUIRE(p.host.game.HostItems()->CountStack(ana, sweet) == 2);
    p.one.Move(HolderActions::Take, 10, goldStack);
    p.Settle();
    for (auto* player : {&p.host, &p.one, &p.two})
        REQUIRE(player->Contents() == Bag{{goldStack, 40}});
    p.one.Move(HolderActions::Take, 15, goldStack);
    p.host.Move(HolderActions::Store, 2, sweet);
    p.Settle();
    for (auto* player : {&p.host, &p.one, &p.two})
        REQUIRE(player->Contents() == Bag{{goldStack, 25}, {sweet, 2}});
    CHECK_FALSE(p.host.items.bag.contains(sweet));
    CHECK(p.one.items.bag.at(goldStack) == 25);
    p.two.Move(HolderActions::Take, 2, sweet);
    p.Settle();
    for (auto* player : {&p.host, &p.one, &p.two})
        CHECK(player->Contents() == Bag{{goldStack, 25}});
    CHECK(p.two.items.bag.at(sweet) == 2);
    CHECK_FALSE(p.one.items.bag.contains(sweet));
}

TEST_CASE("A chest first seen in another cell uses the host's latest contents on first inspection",
          "[world][container-transfer][req:features/items:R1][req:general/same-on-every-game:R4]")
{
    Players p;
    p.one.Contents()[goldStack] = 10;
    p.host.Contents()[goldStack] = 3;
    p.host.game.Holders().Changed(chest.form);
    p.two.Open();
    p.Settle();
    REQUIRE(p.two.Contents() == Bag{{goldStack, 3}});
    CHECK(p.one.receipts == 0);
    CHECK(p.one.Contents() == Bag{{goldStack, 10}});
    p.one.game.Holders().Changed(chest.form);
    p.one.Open();
    p.Settle();
    CHECK(p.one.receipts == 1);
    CHECK(p.one.Contents() == Bag{{goldStack, 3}});
    CHECK(p.one.items.bag.empty());
}

TEST_CASE("A returning character gets the intervening door unlock and the chest's remaining seven gold",
          "[world][container-transfer][req:general/arriving-later:R1]")
{
    constexpr uint32_t gate = 0x1a002;
    constexpr CharacterId returning{802};
    FakeWorld home, away;
    for (auto* port : {&home, &away})
        port->Put(gate, ObjectKind::Door).state.lock = {true, 25};
    Player host(ana, first, &home), firstVisit(ben, second, &away), back(cy, thirdBody, &away);
    REQUIRE(host.game.Join(ana, {first}));
    const auto visit = [&](Player& guest, PlayerId id) {
        for (int i = 0; i < 12; ++i)
        {
            for (auto& packet : guest.game.Outgoing())
                host.game.Bind(id).Receive(std::move(packet.bytes));
            host.game.UpdateAt(0);
            for (auto& packet : host.game.Outgoing())
            {
                REQUIRE(packet.destination == id);
                guest.game.Bind(ana).Receive(std::move(packet.bytes));
            }
            guest.game.UpdateAt(0);
            host.game.BetweenFrames();
            guest.game.BetweenFrames();
        }
    };
    host.Contents()[goldStack] = 50;
    REQUIRE(host.game.Join(ben, {second}, {}, returning));
    visit(firstVisit, ben);
    firstVisit.Open();
    visit(firstVisit, ben);
    REQUIRE(firstVisit.Contents() == host.Contents());
    host.game.Leave(ben);
    home.At(gate).state.lock.locked = false;
    host.game.Objects().Inputs()->Changed(gate, ObjectLocked);
    host.Contents()[goldStack] = 7;
    host.game.Holders().Changed(chest.form);
    host.game.UpdateAt(0);
    host.game.BetweenFrames();
    REQUIRE(away.At(gate).state.lock.locked);
    REQUIRE(firstVisit.Contents() == Bag{{goldStack, 50}});

    // A retired connection cannot be used again. Keep the character but issue a new player and life.
    REQUIRE(host.game.Join(cy, {thirdBody}, {}, returning));
    back.Contents() = firstVisit.Contents();
    visit(back, cy);
    CHECK(away.At(gate).state.lock == ObjectLock{false, 25});
    back.Open();
    visit(back, cy);
    CHECK(back.Contents() == Bag{{goldStack, 7}});
    CHECK(firstVisit.Contents() == Bag{{goldStack, 50}});
}

TEST_CASE("The first guest's gold and coated sword survive the first report and a later arrival",
          "[items][equipment][potions][req:general/arriving-later:R1][req:features/items:R2]")
{
    Players p({}, false);
    p.host.actors.player = Dressed(first);
    const bool early = GENERATE(false, true);
    const int gold = early ? 30 : 70;
    auto hero = Dressed(second);
    hero.hands.right = sword.base;
    if (!early)
    {
        p.one.actors.player = Dressed(second);
        p.Settle();
    }
    auto blade = CoatedSword();
    blade.worn = true;
    p.one.actors.player = hero;
    p.one.items.bag = {{goldStack, gold}, {blade, 1}};
    p.one.game.Items().StackChanged(kGold);
    p.one.game.Items().StackChanged(sword.base);
    p.one.game.BetweenFrames();
    if (early)
        REQUIRE_FALSE(p.host.actors.actors.contains(second.actor));
    p.Settle();
    REQUIRE(p.host.actors.actors.at(second.actor).hands == hero.hands);
    REQUIRE(p.host.game.HostItems()->CountStack(ben, goldStack) == gold);
    REQUIRE(p.host.game.HostItems()->CountStack(ben, blade) == 1);
    REQUIRE(p.host.game.Join(cy, {thirdBody}));
    p.Settle();
    CHECK(p.two.actors.actors.contains(first.actor));
    CHECK(p.two.actors.actors.at(second.actor).hands == hero.hands);
    CHECK(p.two.items.bag.empty());
    CHECK(p.host.items.bag.empty());

    // A dose changes the owner's actual list while both copies still hold the same form.
    auto last = blade;
    last.poisonCount = 1;
    p.one.items.bag.erase(blade);
    p.one.items.bag[last] = 1;
    p.one.game.Items().ReviewBag();
    p.Settle();
    CHECK(p.host.game.HostItems()->CountStack(ben, blade) == 0);
    CHECK(p.host.game.HostItems()->CountStack(ben, last) == 1);
    auto clean = sword;
    clean.worn = true;
    p.one.items.bag.erase(last);
    p.one.items.bag[clean] = 1;
    p.one.game.Items().StackChanged(sword.base);
    p.Settle();
    CHECK(p.host.actors.actors.at(second.actor).hands == hero.hands);
    CHECK(p.two.actors.actors.at(second.actor).hands == hero.hands);
    CHECK(p.host.game.HostItems()->CountStack(ben, last) == 0);
    CHECK(p.host.game.HostItems()->CountStack(ben, clean) == 1);
}

TEST_CASE("A late shopper can receive the first guest's precise recipes without opening a player's bag",
          "[items][potions][barter][req:features/items:R2][req:general/arriving-later:R1]")
{
    Players p({}, false);
    StackKey fortify{kBrewed};
    fortify.mixture = Mixture{false, {{ItemId{0x3eaf3}, 25, 0, 60, 30}}};
    StackKey restore{kBrewed};
    restore.mixture = Mixture{false, {{ItemId{0x3eb15}, 50, 0, 0, 20}}};
    p.one.items.bag = {{fortify, 3}};
    p.host.items.bag = {{restore, 1}};
    p.one.game.Items().StackChanged(kBrewed);
    p.host.game.Items().StackChanged(kBrewed);
    p.Settle();
    REQUIRE(p.host.game.HostItems()->CountStack(ben, fortify) == 3);
    REQUIRE(p.host.game.HostItems()->CountStack(ana, restore) == 1);
    REQUIRE(p.host.game.Join(cy, {thirdBody}, {{coins, 10}}));
    p.Settle();
    OpenShops(p, {});
    Shop(p.one, HolderMove{HolderActions::Store, {fortify, 2}}, 2);
    p.Settle();
    REQUIRE(p.one.items.bag.at(fortify) == 1);
    REQUIRE(p.two.Contents().at(fortify) == 2);
    Shop(p.host, HolderMove{HolderActions::Store, {restore, 1}}, 1, 6);
    p.Settle();
    REQUIRE(p.one.Contents().at(restore) == 1);
    REQUIRE(p.two.Contents().at(fortify) == 2);
    REQUIRE(p.two.Contents().at(restore) == 1);
    Shop(p.two, HolderMove{HolderActions::Take, {fortify, 2}}, 3, 5);
    p.Settle();
    CHECK(p.two.items.bag.at(fortify) == 2);
    CHECK(p.two.items.bag.at(coins) == 4);
    CHECK(p.host.game.HostItems()->CountStack(cy, fortify) == 2);
    CHECK(p.host.game.HostItems()->CountStack(ben, fortify) == 1);
    CHECK_FALSE(p.host.Contents().contains(fortify));
    CHECK(p.host.Contents().at(restore) == 1);
    CHECK(p.one.Contents() == p.host.Contents());
    CHECK(p.two.Contents() == p.host.Contents());
}

TEST_CASE("Either player can store Old Friend without flattening its enchantment or temper",
          "[items][container-transfer][req:features/items:R2][req:general/same-on-every-game:R1]")
{
    Players p;
    const bool stolenAndCoated = GENERATE(false, true);
    auto heirloom = stolenAndCoated ? CoatedSword() : sword;
    if (stolenAndCoated)
        heirloom.owner = ItemId{0x3df17};
    heirloom.name = "Old Friend";
    heirloom.health = 1.4f;
    heirloom.enchantment = ItemId{0x4605A};
    heirloom.enchantCharge = 1000;
    heirloom.charge = 800.f;
    const bool atHost = GENERATE(true, false);
    auto& owner = atHost ? p.host : p.one;
    owner.items.bag[heirloom] = 1;
    owner.game.Items().StackChanged(sword.base);
    p.host.Contents()[sword] = 1;
    for (auto* side : {&p.host, &p.one, &p.two})
        side->Open();
    p.Settle();
    owner.Move(HolderActions::Store, 1, heirloom);
    p.Settle();
    for (auto* side : {&p.host, &p.one, &p.two})
    {
        CHECK(side->Contents() == Bag{{heirloom, 1}, {sword, 1}});
        CHECK(side->items.CountStack(heirloom) == 0);
        CHECK(side->menus.Hover());
    }
    CHECK(p.host.game.HostItems()->CountStack(atHost ? ana : ben, heirloom) == 0);
}

TEST_CASE("A dead actor with extra local death items can still be looted against host stock",
          "[loot][container-transfer][req:features/items:R1][req:general/same-on-every-game:R5]")
{
    Players p;
    constexpr uint32_t form = 0xff123456;
    p.host.actors.population = std::vector<NpcObservation>{{form, 91, Dressed(guard)}};
    p.Settle();
    p.host.actors.population->front().actor->state.dead = true;
    p.host.menus.objects[form] = {91, {}, {{sword, 1}}, true};
    p.Settle();
    const auto& copy = p.one.actors.actors.at(NpcSubject(form));
    REQUIRE(copy.state.dead);
    const HolderMenu body{copy.key.form, 92, true};
    auto& local = p.one.menus.objects[body.form];
    local = {body.handle, {}, {{sword, 2}}, true};
    local.dead = true;
    p.one.menus.refuse = true;
    GameInput input;
    input.loot = LootWorld::Guest;
    input.playing = true;
    input.OpenHolder({body});
    input.Deliver(p.one.game, true);
    p.Settle();
    REQUIRE(p.one.menus.mismatches.size() == 1);
    CHECK(p.one.menus.mismatches.front().first.id.life != LifeId{});
    CHECK(p.one.menus.mismatches.front().second.canSubmit);
    REQUIRE(input.CanTransfer(body.handle));

    p.one.Move(HolderActions::Take, 1, sword, body);
    p.Settle();
    CHECK(p.one.items.bag.at(sword) == 1);
    CHECK(p.host.menus.objects.at(form).items.empty());
}
