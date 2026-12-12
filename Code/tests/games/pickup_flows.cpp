#include <Messages/InventoryMessages.h>
#include <fake/Party.h>
#include <thread>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("A blocked hold consumes release. A new tap takes the carried cup",
          "[physics][req:features/physics:R2][req:general/own-game-first:R5]")
{
    Party p;
    const bool hostHolds = GENERATE(true, false);
    auto& holder = hostHolds ? p.host : p.guest;
    auto& taker = hostHolds ? p.guest : p.host;
    auto& hands = hostHolds ? p.home : p.away;
    auto& bag = hostHolds ? p.away : p.home;
    REQUIRE(Hold(holder, hands));
    REQUIRE(hands.held == cup);
    p.Settle();
    REQUIRE_FALSE(Hold(taker, bag));
    p.Settle();
    CHECK(hands.held == cup);
    CHECK(bag.bag[plainMug] == 0);
    Tap(taker);
    CHECK(bag.objects.at(cup));
    CHECK(bag.bag[plainMug] == 0);
    p.Settle();
    CHECK_FALSE(hands.held);
    CHECK(hands.releases == 1);
    CHECK(hands.removals == 1);
    CHECK(bag.removals == 1);
    CHECK(bag.bag[plainMug] == 1);
    CHECK(hands.bag[plainMug] == 0);
    CHECK(taker.Items().Status()->CountStack(plainMug) == 1);
    CHECK(holder.Items().Status()->CountStack(plainMug) == 0);
    CHECK_FALSE(holder.Items().Status()->objects.at(cup).present);
    CHECK_FALSE(taker.Items().Status()->objects.at(cup).grip);
}

TEST_CASE("Wakes survive the gap between native work and its completion",
          "[engine-scheduling][loose][req:general/once:R1]")
{
    Party p;
    const auto snapshot = p.guest.Items().Status();
    p.Step();
    CHECK(snapshot == p.guest.Items().Status());
    p.away.reader = true;
    p.away.objects.erase(cup);
    Tap(p.guest);
    p.Step();
    CHECK(p.away.writes == 0);
    CHECK(p.away.removals == 0);
    if (GENERATE(true, false))
        p.Step();
    p.away.objects[cup] = true;
    p.away.reader = false;
    p.guest.Items().ReadersFinished();
    p.guest.Items().Appeared(world, cup);
    p.Settle();
    CHECK(p.away.removals == 1);
    CHECK(p.away.writes == 1);
    CHECK(p.away.bag[plainMug] == 1);
    CHECK(snapshot->objects.at(cup).present);
}

TEST_CASE("Release before the grant uses the granted action and carries the reliable final pose",
          "[physics][req:features/physics:R1]")
{
    Party p;
    REQUIRE(Hold(p.guest, p.away));
    p.away.held.reset();
    p.away.positions[cup] = {cup, {}, 0, 9, 4, 2};
    p.guest.BetweenFrames();
    p.Settle();
    CHECK_FALSE(p.guest.Items().Status()->objects.at(cup).grip);
    CHECK_FALSE(p.host.Items().Status()->objects.at(cup).grip);
    CHECK(p.host.Items().Status()->objects.at(cup).pose.x == 9);
}

TEST_CASE("A race for one grip lets the first holder continue. Death clears only that handle",
          "[physics][req:features/physics:R2]")
{
    Party p;
    REQUIRE(Hold(p.guest, p.away));
    p.Receive();
    REQUIRE(Hold(p.host, p.home));
    p.Settle();
    CHECK_FALSE(p.home.held);
    CHECK(p.home.releases == 1);
    CHECK(p.away.held == cup);
    p.host.SetPlayer(ben, {second, false});
    const bool changed = GENERATE(true, false);
    if (changed)
        p.away.held = plate;
    p.Settle();
    CHECK(p.away.releases == (changed ? 0 : 1));
    CHECK(p.away.held == (changed ? std::optional{plate} : std::nullopt));
}

TEST_CASE("Cleanup cannot release a plate or reenter pickup. Late arrivals see absence quietly",
          "[req:general/once:R1][req:features/items:E17]")
{
    Party p;
    REQUIRE(Hold(p.host, p.home));
    p.Settle();
    const auto pinned = p.host.Items().Status();
    const auto action = pinned->objects.at(cup).grip.value_or(Grip{}).action;
    p.home.held = plate;
    p.away.reenter = [&] {
        CHECK_FALSE(p.guest.Items().PickUp(cup));
        p.guest.Update();
        p.guest.BetweenFrames();
    };
    Tap(p.guest);
    Tap(p.guest);
    p.Receive();
    p.host.Items().Moved(world, {cup, action, 45, 10});
    p.Settle();
    CHECK(p.home.held == plate);
    CHECK(p.home.releases == 0);
    CHECK(p.home.removals == 1);
    CHECK(p.away.writes == 1);
    CHECK(p.away.removals == 1);
    CHECK(p.authority.CountStack(ben, plainMug) == 1);
    CHECK(p.host.Items().Status()->objects.at(cup).pose.tick == 0);
    CHECK(pinned->objects.at(cup).present);

    FakeInventory late;
    late.objects[cup] = true;
    const ActorLife third{SubjectId{77}, LifeId{90}};
    Game arrival(world, cy, ana, third, {.inventory = late});
    REQUIRE(p.host.Join(cy, {third}));
    for (auto& packet : p.host.Outgoing())
    {
        REQUIRE(packet.destination == cy);
        arrival.Bind(ana).Receive(std::move(packet.bytes));
    }
    arrival.Update();
    arrival.BetweenFrames();
    CHECK_FALSE(late.objects.at(cup));
    CHECK_FALSE(arrival.Items().Status()->objects.at(cup).present);
    CHECK_FALSE(arrival.Items().Status()->refusal);
    CHECK(arrival.Items().Status()->CountStack(plainMug) == 0);
}

TEST_CASE("A load retires work and incoming callbacks even with reused object numbers",
          "[engine-scheduling][req:features/session:R3]")
{
    FakeInventory local;
    local.objects[cup] = true;
    local.stacks[cup] = {plainMug, 1};
    auto old = std::make_unique<Game>(world, ana, ana, first, GamePorts{.inventory = local});
    REQUIRE(old->Join(ana, {first}));
    REQUIRE(old->Join(ben, {second}));
    const auto callback = old->Bind(ben);
    old->HostItems()->Place({cup, plainMug, true});
    Tap(*old);
    old->Update();
    old->Update();
    REQUIRE_FALSE(old->Items().Status()->objects.at(cup).present);
    old.reset();
    Game next(WorldId{2}, ana, ana, first, {.inventory = local});
    REQUIRE(next.Join(ana, {first}));
    REQUIRE(next.Join(ben, {second}));
    next.HostItems()->Place({cup, plainMug, true});
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestTake>({cup, second}));
    const auto bytes = sender.Outgoing().front().bytes;
    callback.Receive(bytes);
    next.Bind(ben).Receive(bytes);
    next.Update();
    next.BetweenFrames();
    CHECK(local.removals == 0);
    CHECK(local.writes == 0);
    CHECK(next.HostItems()->CountStack(ben, plainMug) == 0);
}

TEST_CASE("A late snapshot carries current motion and private counts. An old rest cannot end a new grip",
          "[physics][req:general/once:R3]")
{
    Party p;
    REQUIRE(Hold(p.guest, p.away));
    p.Settle();
    const auto firstGrip = p.guest.Items().Status()->objects.at(cup).grip.value_or(Grip{});
    REQUIRE(firstGrip.writer == ben);
    const Pose sample{cup, firstGrip.action, 6, 9, 8, 7};
    p.guest.Items().Moved(world, sample);
    p.Settle();
    CHECK(p.host.Items().Status()->objects.at(cup).pose == sample);
    FakeInventory local;
    const ActorLife third{SubjectId{43}, LifeId{88}};
    Game late(world, cy, ana, third, {.inventory = local});
    REQUIRE(p.host.Join(cy, {third}, {{plainMug, 7}}));
    for (auto& packet : p.host.Outgoing())
    {
        REQUIRE(packet.destination == cy);
        late.Bind(ana).Receive(std::move(packet.bytes));
    }
    late.Update();
    late.BetweenFrames();
    CHECK(late.Items().Status()->objects.at(cup).pose == sample);
    CHECK(late.Items().Status()->objects.at(cup).grip == firstGrip);
    CHECK(local.bag[plainMug] == 7);
    CHECK(p.host.Items().Status()->CountStack(plainMug) == 0);
    p.host.Leave(cy);

    p.guest.Items().Moved(world, {cup, firstGrip.action, 7, 10});
    p.guest.Update();
    const auto lost = p.guest.Outgoing();
    REQUIRE(lost.size() == 1);
    CHECK_FALSE(lost.front().reliable);
    p.away.held.reset();
    const Pose rest{cup, firstGrip.action, 8, 11};
    p.guest.Items().LetGo(rest);
    auto reliable = p.guest.Outgoing();
    REQUIRE(reliable.size() == 1);
    CHECK(reliable.front().reliable);
    p.host.Bind(ben).Receive(std::move(reliable.front().bytes));
    p.Settle();
    CHECK(p.host.Items().Status()->objects.at(cup).pose == rest);
    REQUIRE(Hold(p.guest, p.away));
    p.Settle();
    const auto newGrip = p.guest.Items().Status()->objects.at(cup).grip;
    REQUIRE(newGrip);
    CHECK(newGrip != firstGrip);
    p.host.Bind(ben).Receive(lost.front().bytes);
    p.guest.Items().LetGo(rest);
    p.Settle();
    CHECK(p.host.Items().Status()->objects.at(cup).grip == newGrip);
    CHECK(p.host.Items().Status()->objects.at(cup).pose.x == 11);
    CHECK(p.away.held == cup);
}

TEST_CASE("A second failed grab cannot cancel cleanup of the refused grip", "[physics][req:general/own-game-first:R4]")
{
    Party p;
    p.host.SetPlayer(ben, {second, true, true});
    REQUIRE(Hold(p.guest, p.away));
    p.Receive();
    p.host.Update();
    p.Send();
    p.guest.Update();
    REQUIRE(p.guest.Items().Status()->refusal);
    REQUIRE(p.away.held == cup);
    p.host.SetPlayer(ben, {second});
    // The actual hand is still full until the next safe point.
    Hold(p.guest, p.away);
    p.Settle();
    CHECK_FALSE(p.away.held);
    CHECK(p.away.releases == 1);
    CHECK_FALSE(p.guest.Items().Status()->objects.at(cup).grip);
}

TEST_CASE("Workers only post motion. The serial update sends the newest sample of the current grip",
          "[physics][engine-scheduling][req:features/physics:R1]")
{
    Party p;
    REQUIRE(Hold(p.guest, p.away));
    p.Settle();
    const auto grip = p.guest.Items().Status()->objects.at(cup).grip.value_or(Grip{});
    REQUIRE(grip.writer == ben);
    auto& commands = p.guest.Items();
    {
        const std::jthread firstWorker([&] {
            commands.Moved(world, {cup, grip.action, 8, 8});
            commands.Moved(WorldId{1}, {cup, grip.action, 10, 10});
            commands.Moved(world, {cup, ActionId{99}, 15, 15});
        });
        const std::jthread secondWorker([&] {
            commands.Moved(world, {cup, grip.action, 7, 7});
            commands.Appeared(world, cup);
            commands.ReadersFinished();
        });
    }
    p.guest.Update(true);
    CHECK(p.guest.Outgoing().empty());
    p.guest.Update();
    auto packets = p.guest.Outgoing();
    REQUIRE(packets.size() == 1);
    CHECK_FALSE(packets.front().reliable);
    p.host.Bind(ben).Receive(std::move(packets.front().bytes));
    p.Settle();
    CHECK(p.host.Items().Status()->objects.at(cup).pose.tick == 8);
}

TEST_CASE_METHOD(Party, "A late release ends its own grip without rewinding a newer pose",
                 "[physics][req:general/once:R4]")
{
    REQUIRE(Hold(guest, away));
    Settle();
    const auto action = guest.Items().Status()->objects.at(cup).grip.value_or(Grip{}).action;
    guest.Items().Moved(world, {cup, action, 91, 12, 1, 2});
    Settle();
    REQUIRE(host.Items().Status()->objects.at(cup).pose.x == 12);
    away.held.reset();
    guest.Items().LetGo({cup, action, 90, 42, 1, 2});
    Settle();
    CHECK_FALSE(host.Items().Status()->objects.at(cup).grip);
    CHECK_FALSE(guest.Items().Status()->objects.at(cup).grip);
    CHECK(host.Items().Status()->objects.at(cup).pose.x == 12);
    REQUIRE(Hold(host, home));
    Settle();
    guest.Items().LetGo({cup, action, 99, 100, 1, 2});
    Settle();
    CHECK(host.Items().Status()->objects.at(cup).grip.value_or(Grip{}).writer == ana);
    CHECK(home.held == cup);
}

TEST_CASE_METHOD(Party, "A lost stationary pose recovers while the cup stays in the same hand",
                 "[physics][req:features/physics:R1]")
{
    REQUIRE(Hold(guest, away));
    Settle();
    away.positions[cup] = {cup, {}, 0, 10, 20, 32};
    guest.UpdateAt(50);
    guest.BetweenFrames();
    guest.UpdateAt(51);
    auto lost = guest.Outgoing();
    REQUIRE(lost.size() == 1);
    CHECK_FALSE(lost.front().reliable);

    guest.BetweenFrames();
    guest.UpdateAt(52);
    CHECK(guest.Outgoing().empty());
    guest.UpdateAt(350);
    guest.BetweenFrames();
    guest.UpdateAt(351);
    Settle();
    REQUIRE(home.positions.contains(cup));
    CHECK(home.positions.at(cup).z == 32);
    CHECK(home.supported.contains(cup));
    Tap(host);
    Settle();
    CHECK_FALSE(home.supported.contains(cup));
    CHECK(home.bag.at(plainMug) == 1);
}

TEST_CASE_METHOD(Party, "A grab must still resolve on the host after registration",
                 "[physics][req:features/physics:R2]")
{
    home.objects.at(cup) = false;
    REQUIRE(Hold(guest, away));
    Settle();
    CHECK_FALSE(away.held);
    CHECK_FALSE(host.Items().Status()->objects.at(cup).grip);
    CHECK(away.bag[plainMug] == 0);
}

TEST_CASE_METHOD(Party, "Replaying a released press cannot reclaim the cup", "[physics][req:general/once:R1]")
{
    REQUIRE(Hold(guest, away));
    auto sent = guest.Outgoing();
    REQUIRE(sent.size() == 1);
    host.Bind(ben).Receive(sent.front().bytes);
    Settle();
    REQUIRE(host.Items().Status()->objects.at(cup).grip);
    away.held.reset();
    guest.BetweenFrames();
    Settle();
    REQUIRE_FALSE(host.Items().Status()->objects.at(cup).grip);
    host.Bind(ben).Receive(sent.front().bytes);
    Settle();
    CHECK_FALSE(host.Items().Status()->objects.at(cup).grip);
    REQUIRE(Hold(guest, away));
    Settle();
    CHECK(away.held == cup);
    CHECK(host.Items().Status()->objects.at(cup).grip);
}

TEST_CASE_METHOD(Party, "Releasing a blocked hand cannot turn the same hold into a pickup",
                 "[physics][req:features/physics:R2]")
{
    REQUIRE(Hold(host, home));
    Settle();
    away.reenter = [&] { CHECK_FALSE(guest.Items().PickUp(cup)); };
    REQUIRE_FALSE(Hold(guest, away));
    REQUIRE(away.releases == 1);
    away.reenter = {};
    Settle();
    CHECK(home.held == cup);
    CHECK(away.pickups.empty());
    CHECK(authority.CountStack(ben, plainMug) == 0);
}

TEST_CASE_METHOD(Party, "Unlocking controls cannot revive a refused grab", "[physics][req:general/once:R1]")
{
    host.SetPlayer(ben, {second, true, true});
    REQUIRE(Hold(guest, away));
    auto sent = guest.Outgoing();
    REQUIRE(sent.size() == 1);
    host.Bind(ben).Receive(sent.front().bytes);
    Settle();
    REQUIRE_FALSE(away.held);
    host.SetPlayer(ben, {second});
    host.Bind(ben).Receive(sent.front().bytes);
    Settle();
    CHECK_FALSE(host.Items().Status()->objects.at(cup).grip);
    REQUIRE(Hold(guest, away));
    Settle();
    CHECK(away.held == cup);
}

TEST_CASE_METHOD(Party, "A placed record cannot grant a hand without a press", "[physics][req:features/physics:R2]")
{
    authority.Place({plate, plainMug, true, Grip{cy, ActionId{3}}});
    Settle();
    CHECK_FALSE(guest.Items().Status()->objects.contains(plate));
}

TEST_CASE_METHOD(Party, "A refused hand takes priority over a leveled correction in either order",
                 "[physics][req:features/physics:R2][req:features/items:E1]")
{
    away.stacks[cup] = {StackKey{ItemId{71}}, 1};
    away.leveled.insert(cup);
    SECTION("A correction already waiting for its cell cannot delay hand cleanup")
    {
        Tap(guest);
        away.objects.erase(cup);
        Settle();
        REQUIRE(guest.Items().Status()->refusal);
        REQUIRE(guest.Items().Status()->refusal->roll);
        away.objects[cup] = true;
        host.SetPlayer(ben, {second, true, true});
        REQUIRE(Hold(guest, away));
    }
    SECTION("A correction arrives in the same batch after a hand refusal")
    {
        host.SetPlayer(ben, {second, true, true});
        REQUIRE(Hold(guest, away));
        Receive();
        host.Update();
        host.SetPlayer(ben, {second});
        Tap(guest);
    }
    Settle();
    CHECK_FALSE(away.held);
    CHECK(away.releases == 1);
    CHECK(away.pickups.empty());
    CHECK(authority.CountStack(ben, plainMug) == 0);
}
