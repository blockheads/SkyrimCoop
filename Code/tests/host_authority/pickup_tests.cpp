#include <Messages/InventoryMessages.h>
#include <fake/Party.h>
using namespace Coop;
using namespace Coop::Tests;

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
    Party p;
    const AliasStack list{plate, cup, mug};
    p.authority.RegisterAlias(list);
    p.home.holders[plate] = cup;
    InventoryOrders::TakeAlias(p.guest.Items(), cup, plate);
    p.Receive();
    p.host.UpdateAt(0);
    p.host.Leave(ben);
    p.host.BetweenFrames();
    p.host.UpdateAt(0);
    CHECK(p.home.operations.empty());
    CHECK(p.home.holders.at(plate) == cup);
    InventoryOrders::TakeAlias(p.host.Items(), cup, plate);
    p.Settle();
    CHECK(p.home.aliasEvents == 1);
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
    out.Broadcast(MessageFrom<NotifyAliasMoved>({ActionId{1}, plate, ana}));
    out.RelayPose(MessageFrom<NotifyPose>({plate, ActionId{2}, 7}));
    out.Publish(MessageFrom<NotifyAlias>({plate, cup, mug, true}));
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
    CHECK(MessageAs<NotifyAlias>(*changes[1].notice));
}
