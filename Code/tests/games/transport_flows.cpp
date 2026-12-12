#include <fake/ActorGames.h>
#include <fake/PlaybackGames.h>
#include <harness/TestHarness/Play/LocalSession.h>
#include <harness/TestHarness/Play/Session.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
struct LocalGames
{
    FakeInventory here, there;
    LocalSession host{{here}, "Skyrim.esm", {}};
    LocalSession guest{{there}, "Skyrim.esm", {{plainMug, 4}}};
    uint64_t now{};

    void Step()
    {
        host.BetweenFrames();
        guest.BetweenFrames();
        host.Update(++now);
        guest.Update(now);
    }

    void Connect()
    {
        const auto port = host.Host(world);
        REQUIRE(port != 0);
        REQUIRE(guest.Connect(port));
        for (int frame = 0; frame < 500 && guest.Connecting(); ++frame)
            Step();
        REQUIRE(guest.Playing());
        REQUIRE(guest.Playing()->World() == world);
        REQUIRE(host.Playing()->HostItems()->JoinOrder().size() == 2);
    }
};
} // namespace

TEST_CASE_METHOD(LocalGames, "Two games send a pickup through the real ENet listener and the host inbox",
                 "[transport][req:general/own-game-first:R2][req:features/session:R4]")
{
    const bool atHost = GENERATE(true, false);
    here.objects[cup] = there.objects[cup] = true;
    here.stacks[cup] = there.stacks[cup] = {plainMug, 1};
    there.bag[plainMug] = 4;
    Connect();
    const auto& taker = atHost ? host : guest;
    REQUIRE(taker.Callbacks());
    taker.Callbacks()->pickups.Post(cup);
    for (int frame = 0; frame < 100; ++frame)
        Step();
    CHECK_FALSE(here.objects.at(cup));
    CHECK_FALSE(there.objects.at(cup));
    CHECK(here.bag[plainMug] == (atHost ? 1 : 0));
    CHECK(there.bag[plainMug] == (atHost ? 4 : 5));
    CHECK(guest.Totals().SentBytes > 0);
    CHECK(guest.Totals().ReceivedBytes > 0);

    guest.Close();
    for (int frame = 0; frame < 100 && host.Playing()->HostItems()->JoinOrder().size() != 1; ++frame)
        Step();
    CHECK(host.Playing()->HostItems()->JoinOrder().size() == 1);
}

TEST_CASE_METHOD(LocalGames, "A different load order cannot bind a sender or receive the host inventory",
                 "[transport][req:features/session:R6]")
{
    LocalSession incompatible{{there}, "Skyrim.esm,Other.esp", {}};
    const auto port = host.Host(world);
    REQUIRE(port != 0);
    REQUIRE(incompatible.Connect(port));
    for (int frame = 0; frame < 500 && incompatible.Connecting(); ++frame)
    {
        Step();
        incompatible.Update(now);
    }
    CHECK_FALSE(incompatible.Connecting());
    CHECK_FALSE(incompatible.Playing());
    CHECK(host.Playing()->HostItems()->JoinOrder().size() == 1);
}

// The two-guest race from loose_item_flows.cpp. Reverse receipt order and keep the actual ENet connection.
TEST_CASE("Two guests reach for one numbered stack. The first gets it and a late arrival clears it",
          "[transport][loose][req:features/items:R2][req:general/own-game-first:R2]")
{
    const bool reverse = GENERATE(false, true);
    StackKey heirloom{mug};
    heirloom.owner = ItemId{0x111};
    heirloom.name = "Old Friend";
    heirloom.health = 1.4f;
    heirloom.charge = 79.f;
    heirloom.enchantment = ItemId{0x1234};
    FakeInventory home, left, right, late;
    for (auto* native : {&home, &left, &right, &late})
    {
        native->objects[cup] = true;
        native->stacks[cup] = {heirloom, 2};
    }
    LocalSession host{{home}, "loaded", {}};
    LocalSession first{{left}, "loaded", {}};
    LocalSession second{{right}, "loaded", {}};
    LocalSession arrival{{late}, "loaded", {}};
    const auto port = host.Host(world);
    REQUIRE(port);
    REQUIRE(first.Connect(port));
    REQUIRE(second.Connect(port));
    uint64_t now{};
    const auto advance = [&](int aFrames) {
        for (int frame = 0; frame < aFrames; ++frame)
        {
            ++now;
            for (auto* game : {&host, &first, &second, &arrival})
            {
                game->BetweenFrames();
                game->Update(now);
            }
        }
    };
    advance(100);
    auto& winner = reverse ? second : first;
    auto& loser = reverse ? first : second;
    REQUIRE(winner.Callbacks());
    REQUIRE(loser.Callbacks());
    winner.Callbacks()->pickups.Post(cup);
    winner.Update(++now);
    host.Update(now);
    loser.Callbacks()->pickups.Post(cup);
    loser.Update(now);
    advance(100);
    CHECK((reverse ? right : left).pickups == std::vector{Quantity{heirloom, 2}});
    CHECK((reverse ? left : right).pickups.empty());
    CHECK(home.pickups.empty());
    CHECK(left.bag[heirloom] + right.bag[heirloom] == 2);
    CHECK_FALSE(home.objects.at(cup));
    CHECK_FALSE(left.objects.at(cup));
    CHECK_FALSE(right.objects.at(cup));
    REQUIRE(arrival.Connect(port));
    advance(100);
    REQUIRE(arrival.Playing());
    CHECK_FALSE(late.objects.at(cup));
    CHECK(late.pickups.empty());
    CHECK(late.bag.empty());
}

TEST_CASE_METHOD(LocalGames, "Closing a host retires its callback queue and disconnects the other game",
                 "[transport][req:features/session:R5]")
{
    there.bag[plainMug] = 4;
    Connect();
    const auto old = host.Callbacks();
    host.Close();
    REQUIRE_FALSE(host.Callbacks());
    for (int frame = 0; frame < 100 && guest.Playing(); ++frame)
        Step();
    CHECK_FALSE(guest.Playing());
    CHECK_FALSE(guest.Callbacks());
    REQUIRE(host.Host(WorldId{7}));
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
    old->pickups.Post(cup);
    for (int frame = 0; frame < 3; ++frame)
        Step();
    CHECK(here.pickups.empty());
    CHECK(here.objects.at(cup));
}

TEST_CASE("The harness accepts exactly a session id with an optional nonzero join port",
          "[harness][transport][infrastructure]")
{
    const std::string id = "0123456789abcdef0123456789abcdef";
    CHECK(TestHarness::JoinPort(id) == 0);
    CHECK(TestHarness::JoinPort(id + " join 65535") == 65535);
    CHECK(TestHarness::JoinPort(id + " transfer") == 0);
    CHECK(TestHarness::JoinPort(id + " transfer join 42") == 42);
    CHECK_FALSE(TestHarness::JoinPort(id + " transferX"));
    CHECK_FALSE(TestHarness::JoinPort("garbage"));
    CHECK_FALSE(TestHarness::JoinPort(id + " join 65537"));
    CHECK_FALSE(TestHarness::JoinPort(id + " join -1"));
    CHECK_FALSE(TestHarness::JoinPort(id + " join 0"));
    CHECK_FALSE(TestHarness::JoinPort(id + " join 12x"));
    CHECK_FALSE(TestHarness::JoinPort(id + " host"));
}

TEST_CASE_METHOD(LocalGames, "A reference load wakes the winner after an ENet grant without a second pickup",
                 "[transport][req:general/own-game-first:R2]")
{
    here.objects[cup] = there.objects[cup] = true;
    here.stacks[cup] = there.stacks[cup] = {plainMug, 1};
    there.bag[plainMug] = 4;
    Connect();
    guest.BetweenFrames();
    guest.Callbacks()->pickups.Post(cup);
    guest.Update(++now);
    // The reference unloads after the tap has captured the local stack.
    there.objects.erase(cup);
    for (int frame = 0; frame < 100; ++frame)
        Step();
    REQUIRE_FALSE(here.objects.at(cup));
    REQUIRE(there.pickups.empty());
    there.stacks[cup] = {plainMug, 1};
    there.objects[cup] = true;
    for (int i = 0; i < 3; ++i)
        guest.Callbacks()->appeared.Post(cup);
    for (int frame = 0; frame < 10; ++frame)
        Step();
    CHECK(there.pickups == std::vector{Quantity{plainMug, 1}});
    CHECK(there.bag[plainMug] == 5);
}

TEST_CASE_METHOD(LocalGames, "A new native world discards grants before the next between-frame call",
                 "[transport][req:features/session:R3]")
{
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
    there.bag[plainMug] = 4;
    Connect();
    host.Callbacks()->pickups.Post(cup);
    host.Update(++now);
    host.Update(++now);
    REQUIRE_FALSE(host.Playing()->Items().Status()->objects.at(cup).present);
    host.Callbacks()->replaced = true;
    host.BetweenFrames();
    CHECK_FALSE(host.Playing());
    CHECK(here.objects.at(cup));
    CHECK(here.pickups.empty());
}

TEST_CASE_METHOD(LocalGames, "Admission preserves a local inventory change and queues the tap behind it",
                 "[transport][loose][req:features/items:R2]")
{
    here.objects[cup] = there.objects[cup] = true;
    here.stacks[cup] = there.stacks[cup] = {plainMug, 1};
    there.bag[plainMug] = 4;
    const auto port = host.Host(world);
    REQUIRE(port);
    REQUIRE(guest.Connect(port));
    REQUIRE(guest.Connecting());
    guest.Callbacks()->pickups.Post(cup);
    const int changed = GENERATE(2, 6);
    there.bag[plainMug] = changed;
    there.bag[StackKey{ItemId{127}}] = 3;
    there.reader = true;
    for (int frame = 0; frame < 60; ++frame)
        Step();
    REQUIRE(guest.Playing());
    CHECK(there.pickups.empty());
    there.reader = false;
    guest.Playing()->Items().ReadersFinished();
    for (int frame = 0; frame < 60; ++frame)
        Step();
    const auto view = guest.Playing()->Items().Status();
    CHECK(there.adjustments == 0);
    CHECK(there.pickups == std::vector{Quantity{plainMug, 1}});
    CHECK(there.bag.at(plainMug) == changed + 1);
    CHECK(view->CountStack(plainMug) == changed + 1);
    CHECK(host.Playing()->HostItems()->CountStack(view->player, plainMug) == changed + 1);
    CHECK(host.Playing()->HostItems()->CountStack(view->player, StackKey{ItemId{127}}) == 3);
}

TEST_CASE_METHOD(LocalGames, "A native grip is claimed once and a tap takes the held object out of the other hand",
                 "[transport][physics][req:features/physics:R2]")
{
    here.objects[cup] = there.objects[cup] = true;
    here.stacks[cup] = there.stacks[cup] = {plainMug, 1};
    there.bag[plainMug] = 4;
    Connect();
    const bool hostHolds = GENERATE(false, true);
    auto& hands = hostHolds ? here : there;
    const auto& taker = hostHolds ? guest : host;
    const auto& holder = hostHolds ? host : guest;
    hands.held = cup;
    for (int i = 0; i < 30; ++i)
        Step();
    const auto view = taker.Playing()->Items().Status();
    REQUIRE(view->objects.contains(cup));
    REQUIRE(view->objects.at(cup).grip);
    CHECK(view->objects.at(cup).grip->writer == holder.Playing()->Items().Status()->player);
    hands.held.reset();
    for (int i = 0; i < 30; ++i)
        Step();
    CHECK_FALSE(taker.Playing()->Items().Status()->objects.at(cup).grip);
    hands.held = cup;
    for (int i = 0; i < 30; ++i)
        Step();
    REQUIRE(taker.Playing()->Items().Status()->objects.at(cup).grip);
    taker.Callbacks()->pickups.Post(cup);
    for (int i = 0; i < 30; ++i)
        Step();
    CHECK_FALSE(hands.held);
    CHECK(hands.releases == 1);
    CHECK(hands.pickups.empty());
    CHECK_FALSE(here.objects.at(cup));
    CHECK_FALSE(there.objects.at(cup));
    CHECK(here.bag[plainMug] + there.bag[plainMug] == 5);
}

TEST_CASE_METHOD(LocalGames, "A missing host reference releases an unregistered hand without deleting the item",
                 "[transport][physics][req:features/physics:R2]")
{
    there.objects[cup] = true;
    there.stacks[cup] = {plainMug, 1};
    there.bag[plainMug] = 4;
    Connect();
    there.held = cup;
    for (int i = 0; i < 20; ++i)
        Step();
    CHECK_FALSE(there.held);
    CHECK(there.releases == 1);
    CHECK(there.objects.at(cup));
    CHECK(there.deletes == 0);
    CHECK(there.pickups.empty());
    CHECK_FALSE(guest.Playing()->Items().Status()->objects.contains(cup));
}

TEST_CASE_METHOD(LocalGames, "Regrabbing the same cup survives the previous grant and drop",
                 "[transport][physics][req:features/physics:R2]")
{
    here.objects[cup] = there.objects[cup] = true;
    here.stacks[cup] = there.stacks[cup] = {plainMug, 1};
    there.bag[plainMug] = 4;
    Connect();
    there.held = cup;
    guest.BetweenFrames();
    guest.Update(++now);
    const bool granted = GENERATE(false, true);
    if (granted)
        for (int i = 0; i < 20; ++i)
            Step();
    if (GENERATE(false, true))
    {
        there.held.reset();
        guest.BetweenFrames();
    }
    // The hold callback also distinguishes a second press between two hand samples.
    ++there.nativePress;
    there.held = cup;
    guest.BetweenFrames();
    for (int i = 0; i < 40; ++i)
        Step();
    CHECK(there.held == cup);
    CHECK(there.releases == 0);
    const auto view = host.Playing()->Items().Status();
    REQUIRE(view->objects.at(cup).grip);
    CHECK(view->objects.at(cup).grip->writer == guest.Playing()->Items().Status()->player);
    there.held.reset();
    for (int i = 0; i < 20; ++i)
        Step();
    CHECK_FALSE(host.Playing()->Items().Status()->objects.at(cup).grip);
}

TEST_CASE_METHOD(LocalGames, "The other game follows the carried cup and keeps the last position on release",
                 "[transport][physics][req:features/physics:R1]")
{
    here.objects[cup] = there.objects[cup] = true;
    here.stacks[cup] = there.stacks[cup] = {plainMug, 1};
    there.bag[plainMug] = 4;
    Connect();
    const bool hostHolds = GENERATE(true, false);
    auto& local = hostHolds ? here : there;
    auto& remote = hostHolds ? there : here;
    local.held = cup;
    local.positions[cup] = {cup, {}, 0, 10, 20, 30};
    for (int frame = 0; frame < 40; ++frame)
        Step();
    REQUIRE(remote.positions.contains(cup));
    CHECK(remote.positions.at(cup).x == 10);
    CHECK(remote.positions.at(cup).y == 20);
    remote.Gravity(cup);
    CHECK(remote.positions.at(cup).z == 30);
    local.positions[cup].rotation = {0, 0, 1, 0};
    for (int frame = 0; frame < 20; ++frame)
        Step();
    CHECK(remote.positions.at(cup).rotation == local.positions.at(cup).rotation);
    local.positions[cup].x = 27;
    for (int frame = 0; frame < 40; ++frame)
        Step();
    CHECK(remote.positions.at(cup).x == 27);
    local.positions[cup].x = 42;
    local.held.reset();
    for (int frame = 0; frame < 40; ++frame)
        Step();
    CHECK(remote.positions.at(cup).x == 42);
    CHECK_FALSE(remote.supported.contains(cup));
    CHECK(remote.placements == 4);
    CHECK(local.placements == 0);
    CHECK_FALSE(host.Playing()->Items().Status()->objects.at(cup).grip);
}

TEST_CASE_METHOD(LocalGames, "Equip, use and drop update the host copy once readers let go",
                 "[transport][loose][req:features/items:R2]")
{
    there.bag[plainMug] = 4;
    Connect();
    Step(); // Complete the admission read before changing the equipped stack.
    const auto player = guest.Playing()->Items().Status()->player;
    const auto& authority = *host.Playing()->HostItems();
    auto worn = plainMug;
    worn.worn = true;
    there.reader = true;
    there.bag[plainMug] = 3;
    there.bag[worn] = 1;
    guest.Callbacks()->changed.Post(mug);
    guest.Callbacks()->changed.Post(mug);
    for (int frame = 0; frame < 12; ++frame)
        Step();
    CHECK(authority.CountStack(player, plainMug) == 4);
    there.reader = false;
    guest.Playing()->Items().ReadersFinished();
    for (int frame = 0; frame < 12; ++frame)
        Step();
    CHECK(authority.CountStack(player, plainMug) == 3);
    CHECK(authority.CountStack(player, worn) == 1);
    there.bag.erase(worn);
    there.bag[plainMug] = 2;
    guest.Callbacks()->changed.Post(mug);
    for (int frame = 0; frame < 12; ++frame)
        Step();
    CHECK(authority.CountStack(player, plainMug) == 2);
    CHECK(authority.CountStack(player, worn) == 0);
    CHECK(there.adjustments == 0);
}

TEST_CASE_METHOD(LocalGames, "Changing hands before the first reply keeps the newly grabbed plate",
                 "[transport][physics][req:general/own-game-first:R4]")
{
    for (const auto id : {cup, plate})
    {
        here.objects[id] = there.objects[id] = true;
        here.stacks[id] = there.stacks[id] = {plainMug, 1};
    }
    there.bag[plainMug] = 4;
    Connect();
    there.held = cup;
    guest.BetweenFrames();
    guest.Update(++now);
    there.held = plate;
    ++there.nativePress;
    for (int i = 0; i < 40; ++i)
        Step();
    const auto view = host.Playing()->Items().Status();
    REQUIRE(view->objects.contains(plate));
    CHECK_FALSE(view->objects.at(cup).grip);
    CHECK(view->objects.at(plate).grip);
    CHECK(there.held == plate);
    CHECK(there.releases == 0);
}

TEST_CASE_METHOD(LocalGames, "A remote carry waits for unloaded references and retires disabled ones",
                 "[transport][physics][req:features/physics:R1]")
{
    here.objects[cup] = true;
    here.stacks[cup] = there.stacks[cup] = {plainMug, 1};
    there.bag[plainMug] = 4;
    const bool disabled = GENERATE(true, false);
    if (disabled)
        there.objects[cup] = false;
    Connect();
    here.held = cup;
    here.positions[cup] = {cup, {}, 0, 7, 2, 9};
    for (int i = 0; i < 25; ++i)
        Step();
    const auto attempts = there.placementAttempts;
    for (int i = 0; i < 10; ++i)
        Step();
    CHECK(there.placementAttempts == attempts);
    CHECK(there.placements == 0);
    if (!disabled)
    {
        there.objects[cup] = true;
        guest.Callbacks()->appeared.Post(cup);
        for (int i = 0; i < 10; ++i)
            Step();
        REQUIRE(there.positions.contains(cup));
        CHECK(there.positions.at(cup).z == 9);
        CHECK(there.supported.contains(cup));
        const auto attemptsBeforeClose = there.freeAttempts;
        there.busy = true;
        host.Close();
        for (int i = 0; i < 100 && guest.Playing(); ++i)
            guest.Update(++now);
        REQUIRE_FALSE(guest.Playing());
        CHECK(there.freeAttempts == attemptsBeforeClose);
        guest.BetweenFrames();
        CHECK(there.freeAttempts == attemptsBeforeClose + 1);
        CHECK(there.supported.contains(cup));
        there.busy = false;
        guest.BetweenFrames();
        CHECK_FALSE(there.supported.contains(cup));
    }
}

TEST_CASE("The native frame path shows the other player, carries movement to rest and retires the copy",
          "[transport][copies][req:general/arriving-later:R1][req:general/close-enough:R1][req:features/movement:R1]")
{
    FakeInventory hostItems, guestItems;
    FakeCopies home, away;
    FakePlayback here(home), there(away);
    LocalSession host{{hostItems, &home, &here, &here}, "Skyrim.esm", {}};
    LocalSession guest{{guestItems, &away, &there, &there}, "Skyrim.esm", {}};
    home.player = Dressed({});
    away.player = Dressed({});
    away.player->looks.name = "Guest";
    here.player = Location{SubjectId{10}, 1};
    there.player = Location{SubjectId{10}, 100};
    const auto port = host.Host(world);
    REQUIRE(port);
    REQUIRE(guest.Connect(port));
    uint64_t now{1000};
    const auto advance = [&](int aFrames) {
        for (int i = 0; i < aFrames; ++i)
        {
            host.Update(now);
            guest.Update(now + 120000);
            host.BetweenFrames();
            guest.BetweenFrames();
            now += 20;
        }
    };
    const bool leaveOnFirstCopy = GENERATE(true, false);
    CAPTURE(leaveOnFirstCopy);
    if (leaveOnFirstCopy)
    {
        away.hasProcess = false;
        for (int i = 0; i < 150 && away.actors.empty(); ++i)
            advance(1);
        REQUIRE(away.actors.size() == 1);
        REQUIRE_FALSE(away.actors.begin()->second.process);
        const auto id = away.actors.begin()->first;
        guest.Close();
        advance(100);
        CHECK(guest.Closed());
        CHECK(away.actors.empty());
        CHECK(home.actors.empty());
        CHECK(away.deleted == std::multiset<SubjectId>{id});
        return;
    }
    advance(150);
    REQUIRE(host.Playing());
    REQUIRE(guest.Playing());
    const auto other = guest.Playing()->Actors().Status()->local;
    const auto self = host.Playing()->Actors().Status()->local;
    REQUIRE(home.actors.size() == 1);
    REQUIRE(away.actors.size() == 1);
    CHECK(home.actors.at(other.actor).looks == away.player->looks);
    CHECK(away.actors.at(self.actor).looks == home.player->looks);
    CHECK(home.actors.at(other.actor).hands == away.player->hands);
    REQUIRE(here.positions.at(other.actor) == *there.player);
    REQUIRE(host.Playing()->Movement().Current(other.actor));
    CHECK(host.Playing()->Movement().Current(other.actor)->resting);
    const auto calls = home.calls.size();
    const ActorKey key{world, other, 20, 2, 3, 4};
    there.local[other.actor] = key;
    auto point = Loop(1, now + 120000);
    point.next.stream.body = other;
    there.Emit(key, point);
    there.Emit(key, {point.next, {Event(31), StepAt(point.tick + 60)}});
    advance(30);
    CHECK(here.restores == std::vector{point});
    CHECK(guest.SentBytes().at("RequestGraphRun") > 0);
    CHECK(host.SentBytes().at("NotifyActorRecord") > 0);
    CHECK(here.events.size() == 1);
    CHECK(home.calls.size() == calls);
    for (int i = 0; i < 45; ++i)
    {
        there.player->x += 3;
        there.player->yaw += 0.01f;
        advance(1);
    }
    CHECK(here.positions.at(other.actor).x > 150);
    there.player->grounded = false;
    there.player->z += 35;
    advance(10);
    CHECK(here.positions.at(other.actor).z == 35);
    there.player = Location{SubjectId{12}, -180, 80, 125, 2.1f};
    away.player->hands = {};
    away.player->inventory.clear();
    advance(50);
    CHECK(here.positions.at(other.actor) == *there.player);
    CHECK(host.Playing()->Movement().Current(other.actor)->resting);
    CHECK(home.actors.at(other.actor).hands == Hands{});
    CHECK(home.actors.at(other.actor).inventory.empty());
    const auto gone = home.actors.at(other.actor).key;
    home.actors.erase(other.actor);
    home.changes.push_back({gone, {}});
    advance(30);
    REQUIRE(home.actors.contains(other.actor));
    CHECK(home.actors.at(other.actor).key.registration != gone.registration);
    CHECK(host.Playing()->Actors().Status()->actors.at(other.actor).ready);
    const auto previous = home.actors.at(other.actor).key;
    home.Rebuild(other.actor);
    home.changes.push_back({previous, home.actors.at(other.actor).key});
    advance(30);
    CHECK(home.actors.at(other.actor).looks == away.player->looks);
    guest.Close();
    advance(100);
    CHECK(home.actors.empty());
    CHECK(away.actors.empty());
    // The host retires one player. The guest clears its entire session.
    CHECK(home.deleted == std::multiset<SubjectId>{other.actor});
    CHECK(away.deleted == std::multiset<SubjectId>{self.actor});
}
