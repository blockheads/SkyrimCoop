#include <Messages/InventoryMessages.h>
#include <fake/ArrivalPackets.h>
#include <fake/FixtureGame.h>
#include <fake/Party.h>
#include <party/rules/Ownership.h>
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
    std::jthread([&] {
        p.guest.Items().ReadersFinished();
        p.guest.Items().Appeared(world, cup);
    }).join();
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
    p.home.held = plate;
    p.away.reenter = [&] {
        CHECK_FALSE(p.guest.Items().PickUp(cup));
        p.guest.UpdateAt(0);
        p.guest.BetweenFrames();
    };
    Tap(p.guest);
    Tap(p.guest);
    p.Receive();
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
    DeliverArrival(p.host, arrival);
    arrival.UpdateAt(0);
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
    auto old = std::make_unique<FixtureGame>(world, ana, ana, first, GamePorts{.inventory = local});
    REQUIRE(old->Join(ana, {first}));
    REQUIRE(old->Join(ben, {second}));
    const auto callback = old->Bind(ben);
    old->HostItems()->Place({cup, plainMug, true});
    Tap(*old);
    old->UpdateAt(0);
    old->UpdateAt(0);
    REQUIRE_FALSE(old->Items().Status()->objects.at(cup).present);
    old.reset();
    FixtureGame next(WorldId{2}, ana, ana, first, {.inventory = local});
    REQUIRE(next.Join(ana, {first}));
    REQUIRE(next.Join(ben, {second}));
    next.HostItems()->Place({cup, plainMug, true});
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestTake>({cup, second}));
    const auto bytes = sender.Outgoing().front().bytes;
    callback.Receive(bytes);
    next.Bind(ben).Receive(bytes);
    next.UpdateAt(0);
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
    p.away.positions[cup] = {cup, {}, 0, 9, 8, 7};
    p.Settle();
    const auto sample = p.host.Items().Status()->objects.at(cup).pose;
    CHECK(sample == Pose{cup, firstGrip.action, sample.tick, 9, 8, 7});
    FakeInventory local;
    const ActorLife third{SubjectId{43}, LifeId{88}};
    Game late(world, cy, ana, third, {.inventory = local});
    REQUIRE(p.host.Join(cy, {third}, {{plainMug, 7}}));
    DeliverArrival(p.host, late);
    late.UpdateAt(0);
    late.BetweenFrames();
    CHECK(late.Items().Status()->objects.at(cup).pose == sample);
    CHECK(late.Items().Status()->objects.at(cup).grip == firstGrip);
    CHECK(local.bag[plainMug] == 7);
    CHECK(p.host.Items().Status()->CountStack(plainMug) == 0);
    p.host.Leave(cy);

    p.away.positions[cup].x = 10;
    p.guest.BetweenFrames();
    const auto lost = p.guest.Outgoing();
    REQUIRE(lost.size() == 1);
    CHECK_FALSE(lost.front().reliable);
    p.away.held.reset();
    const Pose rest{cup, firstGrip.action, sample.tick + 2, 11};
    p.away.positions[cup] = rest;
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
    p.host.UpdateAt(0);
    p.Send();
    p.guest.UpdateAt(0);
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

TEST_CASE_METHOD(Party, "A late release ends its own grip without rewinding a newer pose",
                 "[physics][req:general/once:R4]")
{
    REQUIRE(Hold(guest, away));
    Settle();
    const auto action = guest.Items().Status()->objects.at(cup).grip.value_or(Grip{}).action;
    away.positions[cup] = {cup, {}, 0, 12, 1, 2};
    Settle();
    REQUIRE(host.Items().Status()->objects.at(cup).pose.x == 12);
    away.held.reset();
    guest.Items().LetGo({cup, action, 0, 42, 1, 2});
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
    // The refresh, sampled at 350, reaches the host at once. The previous placement wrote it on arrival with
    // the host still at time 0. Now the host shows it when its clock, 60 ms behind, reaches 350.
    Receive();
    for (uint64_t at = 351; at < 410; ++at)
    {
        host.UpdateAt(at);
        host.BetweenFrames();
        CHECK_FALSE(home.positions.contains(cup));
    }
    host.UpdateAt(410);
    host.BetweenFrames();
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
        host.UpdateAt(0);
        host.SetPlayer(ben, {second});
        Tap(guest);
    }
    Settle();
    CHECK_FALSE(away.held);
    CHECK(away.releases == 1);
    CHECK(away.pickups.empty());
    CHECK(authority.CountStack(ben, plainMug) == 0);
}

namespace
{
// PickLeveledBase (20232) rolls a placed leveled item in each game.
constexpr ItemId guestPick{71}, hostPick{72};

struct LeveledParty : Party
{
    LeveledParty()
    {
        home.stacks[plate] = {StackKey{hostPick}, 1};
        away.stacks[plate] = {StackKey{guestPick}, 1};
        home.leveled.insert(plate);
        away.leveled.insert(plate);
        home.objects[plate] = away.objects[plate] = true;
    }
    [[nodiscard]] ItemId Shown() const
    {
        return away.stacks.at(plate).item.base;
    }
};
} // namespace

TEST_CASE_METHOD(LeveledParty, "The host's pick of a placed leveled item replaces the guest's own before any tap",
                 "[physics][req:features/items:E1][req:general/same-on-every-game:R5]")
{
    host.Items().PlacedPicked(plate);
    Settle();
    CHECK(Shown() == hostPick);
    CHECK(home.stacks.at(plate).item.base == hostPick);
    CHECK(away.pickups.empty());
    CHECK(home.pickups.empty());
    CHECK(authority.CountStack(ben, StackKey{hostPick}) == 0);

    CHECK(away.rolled == 1);
    CHECK(home.rolled == 0); // the host applying its own notice repeats nothing

    SECTION("The same roll twice writes nothing more")
    {
        host.Items().PlacedPicked(plate);
        Settle();
        CHECK(Shown() == hostPick);
        CHECK(away.rolled == 1);
    }
}

TEST_CASE_METHOD(LeveledParty, "A guest's own later pick of the item gives way to the host's again",
                 "[physics][req:features/items:E1][req:general/same-on-every-game:R5]")
{
    // A due cell reset (19286) picks again on the game that loads the cell; the host's world resets only with the host.
    host.Items().PlacedPicked(plate);
    Settle();
    REQUIRE(Shown() == hostPick);
    away.stacks.at(plate).item.base = ItemId{73};
    guest.Items().PlacedPicked(plate);
    Settle();
    CHECK(Shown() == hostPick);
    CHECK(away.rolled == 2);
    CHECK(away.pickups.empty());

    SECTION("Once the host takes the item its kept pick is dropped")
    {
        REQUIRE(host.Items().PickUp(plate));
        Settle();
        REQUIRE(home.pickups.size() == 1);
        away.stacks[plate] = {StackKey{ItemId{73}}, 1};
        away.objects[plate] = true;
        guest.Items().PlacedPicked(plate);
        Settle();
        CHECK(away.rolled == 2);
    }
}

TEST_CASE_METHOD(LeveledParty, "A host's pick waits for the guest to load the item's cell",
                 "[physics][req:features/items:E1][req:general/arriving-later:R1]")
{
    away.objects.erase(plate);
    host.Items().PlacedPicked(plate);
    Settle();
    CHECK(Shown() == guestPick);
    away.objects[plate] = true;
    guest.Items().Appeared(world, plate);
    Settle();
    CHECK(Shown() == hostPick);
}

TEST_CASE_METHOD(LeveledParty,
                 "An unscripted placed leveled item whose guest roll came up empty takes the host's pick when its cell loads",
                 "[physics][placed-roll][req:features/items:E1][req:general/same-on-every-game:R5]")
{
    // An empty leveled list keeps DummyPotion01: PickLeveledBase (20232) does not mark 0x80, and 19731 sends no
    // TESObjectLoadedEvent for an unscripted, unaliased reference.
    constexpr ItemId dummyPotion{0x6A07E};
    away.objects.erase(plate);
    away.stacks[plate] = {StackKey{dummyPotion}, 1};

    SECTION("Waiting host pick wakes on TESCellFullyLoadedEvent")
    {
        host.Items().PlacedPicked(plate);
        Settle();
        CHECK(Shown() == dummyPotion);
        CHECK(away.rolled == 0);
        // The guest enters the cell; its roll came up empty, so only TESCellFullyLoadedEvent fires.
        away.objects[plate] = true;
        guest.Items().CellLoaded();
        Settle();
        CHECK(Shown() == hostPick);
        CHECK(away.rolled == 1);
        CHECK(away.pickups.empty());
    }

    SECTION("Waiting removal of an unscripted item also wakes on TESCellFullyLoadedEvent")
    {
        REQUIRE(host.Items().PickUp(plate));
        Settle();
        REQUIRE(home.pickups.size() == 1);
        away.objects[plate] = true;
        guest.Items().CellLoaded();
        Settle();
        CHECK_FALSE(away.objects.at(plate));
    }
}

TEST_CASE_METHOD(LeveledParty, "A host's pick changes nothing once the item is taken, held or tracked",
                 "[physics][req:features/items:E1]")
{
    SECTION("Gone from the guest's world")
    {
        away.objects[plate] = false;
    }
    SECTION("In the guest's hand")
    {
        away.held = plate;
    }
    SECTION("Already a loose item the host tracks (moved or dropped)")
    {
        authority.Place({plate, StackKey{guestPick}, true});
        Settle();
    }
    host.Items().PlacedPicked(plate);
    Settle();
    CHECK(Shown() == guestPick);
    CHECK(away.pickups.empty());
    CHECK(authority.CountStack(ben, StackKey{guestPick}) == 0);
}

TEST_CASE_METHOD(LeveledParty, "A guest's own pick is never published", "[physics][req:features/items:E1]")
{
    guest.Items().PlacedPicked(plate);
    Settle();
    CHECK(home.stacks.at(plate).item.base == hostPick);
    CHECK(Shown() == guestPick);
}

TEST_CASE("A pick still waiting for its cell ends with the guest's session",
          "[physics][req:features/items:E1][req:general/arriving-later:R1]")
{
    FakeInventory home, away;
    FakeHolders homeHolders{home}, awayHolders{away};
    FixtureGame host{world, ana, ana, first, {.inventory = home, .holders = &homeHolders}};
    REQUIRE(host.Join(ana, {first}));
    home.stacks[plate] = {StackKey{hostPick}, 1};
    away.stacks[plate] = {StackKey{guestPick}, 1};
    home.leveled.insert(plate);
    away.leveled.insert(plate);
    home.objects[plate] = true;
    const auto play = [&](Game& aGuest, PlayerId aPlayer, int aFrames) {
        for (int frame = 0; frame < aFrames; ++frame)
        {
            for (auto& packet : aGuest.Outgoing())
                host.Bind(aPlayer).Receive(std::move(packet.bytes));
            host.UpdateAt(0);
            for (auto& packet : host.Outgoing())
                if (packet.destination == aPlayer)
                    aGuest.Bind(ana).Receive(std::move(packet.bytes));
            aGuest.UpdateAt(0);
            host.BetweenFrames();
            aGuest.BetweenFrames();
        }
    };
    {
        auto guest = std::make_unique<Game>(world, ben, ana, second, GamePorts{.inventory = away, .holders = &awayHolders});
        REQUIRE(host.Join(ben, {second}));
        play(*guest, ben, 3);
        host.Items().PlacedPicked(plate); // the guest has not loaded the cell
        play(*guest, ben, 3);
        CHECK(away.stacks.at(plate).item.base == guestPick);
        host.Leave(ben);
    }
    // The next session's world is the host's image (its pick included); nothing old is written over it.
    away.objects[plate] = true;
    away.stacks.at(plate).item.base = ItemId{74};
    // A new game on the same native world: the friend's next session (a new player id here).
    constexpr ActorLife third{SubjectId{0x300000002}, LifeId{0xFF233444}};
    auto again = std::make_unique<Game>(world, cy, ana, third, GamePorts{.inventory = away, .holders = &awayHolders});
    REQUIRE(host.Join(cy, {third}));
    again->Items().Appeared(world, plate);
    play(*again, cy, 5);
    CHECK(away.stacks.at(plate).item.base == ItemId{74});
    CHECK(away.rolled == 0);
}

// A script on a placed scroll (defaultAddToLinkOnLoadScript) puts it into a chest as its cell loads, on the host only.
TEST_CASE_METHOD(Party, "A placed item the host's game deletes leaves every game",
                 "[loose][req:features/items:R2][req:general/same-on-every-game:R1]")
{
    const LooseItem scroll{.object = plate, .item = plainMug};
    home.objects[plate] = away.objects[plate] = true;
    home.stacks[plate] = away.stacks[plate] = {plainMug, 1};
    const auto deletes = [&](Game& aGame, FakeInventory& aNative) {
        aNative.objects.at(plate) = false;
        aNative.removed.insert(plate);
        aGame.Items().PlacedDeleted(scroll);
    };
    SECTION("On the host")
    {
        deletes(host, home);
        Settle();
        CHECK_FALSE(away.objects.at(plate));
        CHECK(away.removals == 1);
        CHECK(away.bag[plainMug] == 0);
        // The guest's late tap finds it gone on the host.
        away.objects.at(plate) = true;
        REQUIRE(guest.Items().PickUp(plate));
        Settle();
        CHECK(away.bag[plainMug] == 0);
        CHECK(authority.CountStack(ben, plainMug) == 0);
    }
    SECTION("A quest holds it, as it does most of the script's items")
    {
        auto& note = home.stacks[plate];
        note.item.alias = AliasId(0xD8E56, 5);
        away.stacks[plate] = note;
        if (GENERATE(false, true)) // moved before
            authority.Place({plate, note.item, true});
        deletes(host, home);
        Settle();
        CHECK_FALSE(away.objects.at(plate));
        CHECK(away.removals == 1);
    }
    SECTION("While the guest's cell is not loaded")
    {
        away.objects.erase(plate);
        deletes(host, home);
        Settle();
        CHECK(away.removals == 0);
        away.objects[plate] = true;
        guest.Items().Appeared(world, plate);
        Settle();
        CHECK_FALSE(away.objects.at(plate));
    }
    SECTION("As the guest takes it")
    {
        REQUIRE(guest.Items().PickUp(plate));
        Settle();
        REQUIRE(away.bag[plainMug] == 1);
        deletes(host, home); // The host's own copy goes with the take.
        Settle();
        CHECK(away.bag[plainMug] == 1);
        CHECK(authority.CountStack(ben, plainMug) == 1);
    }
    SECTION("Only disabled once the host asks again")
    {
        home.disabled.insert(plate);
        host.Items().PlacedDeleted(scroll);
        Settle();
        CHECK(away.objects.at(plate));
        CHECK(away.removals == 0);
    }
    SECTION("On the guest alone")
    {
        deletes(guest, away);
        Settle();
        CHECK(home.objects.at(plate));
    }
}

// GarbageCollector::Add 36459 flags a reference it frees as deleted and takes its form id: nothing finds it until its
// cell loads again.
TEST_CASE_METHOD(Party, "A placed item Skyrim frees is there again on the return",
                 "[loose][req:features/items:R2][req:general/same-on-every-game:R1]")
{
    const LooseItem ladle{.object = plate, .item = plainMug};
    home.stacks[plate] = away.stacks[plate] = {plainMug, 1};
    const auto frees = [&](Game& aGame, FakeInventory& aNative) {
        aNative.objects.erase(plate);
        aGame.Items().PlacedDeleted(ladle);
    };
    frees(host, home);
    frees(guest, away);
    Settle();
    for (auto* native : {&home, &away})
        native->objects[plate] = true;
    host.Items().Appeared(world, plate);
    guest.Items().Appeared(world, plate);
    Settle();
    CHECK(home.objects.at(plate));
    CHECK(away.objects.at(plate));
    CHECK(home.removals == 0);
    CHECK(away.removals == 0);
}
