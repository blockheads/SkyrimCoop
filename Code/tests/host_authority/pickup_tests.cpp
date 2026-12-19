#include <Messages/HolderMessages.h>
#include <Messages/InventoryMessages.h>
#include <core/rules/ImageSubject.h>
#include <fake/ActorGames.h>
#include <fake/ChestGames.h>
#include <party/rules/Ownership.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("Neither player can transfer from a gift menu without its script ticket",
          "[Items][gift-menu][req:features/dialogue:R5][req:general/once:R4]")
{
    constexpr HolderMenu innkeeper{0x13486, 22, true};
    FakeInventory inventory;
    FakeHolders menus{inventory};
    FakeCopies actors;
    FixtureGame host{world, ana, ana, first, {.inventory = inventory, .copies = &actors, .holders = &menus}};
    REQUIRE(host.Join(ana, {first}));
    REQUIRE(host.Join(ben, {second}));
    actors.population = std::vector<NpcObservation>{{innkeeper.form, innkeeper.handle, Dressed({})}};
    menus.objects[innkeeper.form] = {innkeeper.handle, {}, {{plainMug, 1}}};
    uint64_t now{};
    const auto settle = [&] {
        for (int i = 0; i < 12; ++i)
        {
            host.UpdateAt(now += 16);
            host.BetweenFrames();
        }
    };
    settle();

    const HolderMove take{HolderActions::Receive, {plainMug, 1}};
    const HolderId npc{SubjectId{innkeeper.form}, LifeId{1}};
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestHolder>({second, npc, 1, take}));
    for (auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    settle();
    CHECK(host.HostItems()->CountStack(ben, plainMug) == 0);
    CHECK(menus.objects.at(innkeeper.form).items == Bag{{plainMug, 1}});

    host.Holders().Use({innkeeper, take});
    settle();
    CHECK(host.HostItems()->CountStack(ana, plainMug) == 0);
    CHECK(inventory.CountStack(plainMug) == 0);
    CHECK(menus.objects.at(innkeeper.form).items == Bag{{plainMug, 1}});
}

TEST_CASE("Host input queues behind a guest already received", "[Items][req:general/own-game-first:R4]")
{
    Party p;
    Tap(p.guest);
    p.Receive();
    Tap(p.host);
    p.host.UpdateAt(0, true);
    CHECK(p.authority.CountStack(ben, plainMug) == 0);
    p.host.UpdateAt(0);
    CHECK(p.authority.CountStack(ben, plainMug) == 1);
    CHECK(p.authority.CountStack(ana, plainMug) == 0);
    p.Settle();
    REQUIRE(p.host.Items().Status()->refusal);
    CHECK(p.host.Items().Status()->refusal.value_or(Unavailable{}).reason == Reason::Gone);
    CHECK_FALSE(p.guest.Items().Status()->refusal);
}

TEST_CASE("A forged life, unbound connection, truncated input and departed sender cannot take", "[Items][router]")
{
    Party p;
    REQUIRE_FALSE(p.guest.HostItems());
    p.guest.Leave(ana);
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestTake>({cup, first}));
    p.host.Bind(ben).Receive(sender.Outgoing().front().bytes);
    auto stale = second;
    stale.life = LifeId{9};
    sender.Send(MessageFrom<RequestTake>({cup, stale}));
    p.host.Bind(ben).Receive(sender.Outgoing().front().bytes);
    sender.Send(MessageFrom<RequestTake>({cup, second}));
    const auto bytes = sender.Outgoing().front().bytes;
    p.host.Bind(cy).Receive(bytes);
    p.host.Bind(ana).Receive(bytes);
    p.host.Bind(ben).Receive(bytes.substr(0, bytes.size() - 1));
    p.Settle();
    REQUIRE(p.guest.Items().Status()->refusal);
    CHECK(p.guest.Items().Status()->refusal.value_or(Unavailable{}).reason == Reason::Ineligible);
    CHECK(p.authority.CountStack(ben, plainMug) == 0);
    CHECK(p.authority.CountStack(ana, plainMug) == 0);
    const auto departed = p.host.Bind(ben);
    departed.Receive(bytes);
    p.host.Leave(ben);
    departed.Receive(bytes);
    CHECK_FALSE(p.host.Join(ben, {second}));
    p.host.UpdateAt(0);
    Tap(p.host);
    p.host.UpdateAt(0);
    CHECK(p.authority.CountStack(ana, plainMug) == 1);
}

TEST_CASE("All features allocate from the same world action sequence", "[router]")
{
    Session session(world, ana, ana);
    HostOutput one(session), two(session);
    const auto action = one.NewAction();
    CHECK(action != two.NewAction());
}

TEST_CASE_METHOD(Party, "The host must resolve a live reference before an unregistered pickup", "[Items][stack]")
{
    const Quantity arrows{StackKey{ItemId{0x1397D}}, 20};
    away.objects[plate] = true;
    away.stacks[plate] = arrows;
    guest.Items().PickUp(plate);
    Settle();
    CHECK(authority.CountStack(ben, arrows.item) == 0);
    CHECK(away.objects.at(plate));
    CHECK(away.pickups.empty());
    CHECK_FALSE(guest.Items().Status()->objects.contains(plate));

    home.objects[plate] = true;
    home.stacks[plate] = arrows;
    guest.Items().PickUp(plate);
    Receive();
    host.Items().PickUp(plate);
    Settle();
    CHECK(home.inspections == 2);
    CHECK(authority.CountStack(ana, arrows.item) == 0);
    CHECK(authority.CountStack(ben, arrows.item) == 20);
    CHECK(away.pickups == std::vector{arrows});
    CHECK(home.pickups.empty());
    CHECK_FALSE(home.objects.at(plate));
}

TEST_CASE_METHOD(Party, "A guest who takes shop goods by hand keeps the owner's mark, since only the host grants a sale",
                 "[Items][loose]")
{
    auto owned = plainMug;
    owned.owner = ItemId{0x9CAF5};
    home.objects[plate] = away.objects[plate] = true;
    home.stacks[plate] = away.stacks[plate] = {owned, 1};
    REQUIRE(guest.Items().PickUp(plate));
    Settle();
    CHECK(away.pickups == std::vector{Quantity{owned, 1}});
    CHECK(authority.CountStack(ben, owned) == 1);
    CHECK(authority.CountStack(ben, plainMug) == 0);
}

TEST_CASE_METHOD(Party, "The host takes an image name only for a reference its own image named",
                 "[Items][image][req:features/items:R2]")
{
    // A game that joined later can hold a save-created reference the host's image never had.
    const Quantity spoon{StackKey{ItemId{0x33765}}, 1};
    constexpr DropSite inn{0x13487, 0, {45, 63, 89}, {0, 0, 2}};
    const NativeDrop there{0xff000f99, 7788}, here{0xff000f99, 3344};
    const auto name = ImageId(there.form);
    away.loose[there] = {spoon, inn};
    REQUIRE(away.NameImage(&ImageId) == 1);
    guest.Items().PickUp(name);
    Settle();
    CHECK(authority.CountStack(ben, spoon.item) == 0);
    CHECK(away.pickups.empty());
    CHECK(away.loose.contains(there));

    home.loose[here] = {spoon, inn};
    REQUIRE(home.NameImage(&ImageId) == 1);
    guest.Items().PickUp(name);
    Settle();
    CHECK(authority.CountStack(ben, spoon.item) == 1);
    CHECK(away.pickups == std::vector{spoon});
    CHECK(home.loose.empty());
}

TEST_CASE("Only the full host stack can transfer, and a failed transfer leaves it available", "[Items][stack]")
{
    Party p({}, {{plainMug, INT32_MAX - 19}});
    p.home.stacks[cup] = p.away.stacks[cup] = {plainMug, 20};
    p.guest.Items().PickUp(cup);
    p.Settle();
    REQUIRE(p.guest.Items().Status()->refusal);
    CHECK(p.guest.Items().Status()->refusal->reason == Reason::Overflow);
    CHECK(p.home.objects.at(cup));
    CHECK(p.authority.CountStack(ben, plainMug) == INT32_MAX - 19);
    p.host.Items().PickUp(cup);
    p.Settle();
    CHECK(p.authority.CountStack(ana, plainMug) == 20);
    REQUIRE(p.home.pickups.size() == 1);
    CHECK(p.home.pickups.front().count == 20);
}

TEST_CASE("Disconnect between approval and execution cancels a queued alias move", "[Items][req:general/once:R4]")
{
    ChestGames p;
    StackKey item{ItemId{0x39654}};
    item.alias = AliasId(0x39645, 16);
    const bool placed = GENERATE(false, true);
    if (placed)
    {
        p.home.objects[plate] = p.away.objects[plate] = true;
        p.home.stacks[plate] = p.away.stacks[plate] = {item, 1};
        REQUIRE(p.guest.Items().PickUp(plate));
    }
    else
    {
        p.PutList(item);
        p.OpenChest();
        p.guest.Holders().Use({p.there, HolderMove{HolderActions::Take, {item, 1}}});
        p.guest.BetweenFrames();
    }
    p.Receive();
    p.host.UpdateAt(0);
    p.host.Leave(ben);
    p.host.BetweenFrames();
    p.host.UpdateAt(0);
    CHECK(p.home.pickupAttempts == 0);
    CHECK(p.home.aliasEvents == 0);
    CHECK_FALSE(p.home.bag.contains(item));
    if (placed)
    {
        CHECK(p.home.objects.at(plate));
        REQUIRE(p.host.Items().PickUp(plate));
    }
    else
    {
        CHECK(p.home.holders.at(item.alias) == SubjectId{p.here.form});
        p.host.Holders().Use({p.here, HolderMove{HolderActions::Take, {item, 1}}});
    }
    p.Settle();
    CHECK(p.home.aliasEvents == (placed ? 0 : 1));
    CHECK(p.home.pickupAttempts == (placed ? 1 : 0));
    CHECK(p.authority.CountStack(ana, item) == 1);
}

TEST_CASE("After capture a visitor gets durable edits in order and skips past effects",
          "[join][req:general/arriving-later:R1][req:general/arriving-later:R3]")
{
    Session host(world, ana, ana), guest(world, ben, ana);
    HostOutput out(host);
    REQUIRE(host.Admit(ana));
    REQUIRE(host.Reserve(ben));
    out.Publish(MessageFrom<NotifyLooseItem>({cup, plainMug, true}));
    host.Retain(ben);
    out.Publish(MessageFrom<NotifyTaken>({cup}));
    StackKey book{ItemId{0x39654}};
    book.alias = AliasId(0x39645, 16);
    const HolderBinding receipt{{SubjectId{0x1a001}}, {HolderActions::Take, {book, 1}}};
    out.Publish(MessageFrom<NotifyHolderBinding>(receipt));
    out.Broadcast(MessageFrom<NotifyAliasMoved>({ActionId{1}, book.alias, ana}));
    out.RelayPose(MessageFrom<NotifyPose>({plate, ActionId{2}, 7}));
    CHECK(host.Outgoing().empty());
    CHECK(host.Drain().size() == 5);

    host.Activate(ben);
    for (auto& packet : host.Outgoing())
    {
        CHECK(packet.destination == ben);
        CHECK(packet.reliable);
        guest.Bind(ana).Receive(std::move(packet.bytes));
    }
    const auto changes = guest.Drain();
    REQUIRE(changes.size() == 2);
    REQUIRE(changes[0].notice);
    REQUIRE(changes[1].notice);
    CHECK(MessageAs<NotifyTaken>(*changes[0].notice));
    const auto* binding = MessageAs<NotifyHolderBinding>(*changes[1].notice);
    REQUIRE(binding);
    CHECK(binding->holder == receipt.holder);
    CHECK(binding->move == receipt.move);
}
