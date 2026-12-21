#include <Messages/AdmissionMessages.h>
#include <Messages/PartyToolsMessages.h>
#include <Wire/Serialization.h>
#include <algorithm>
#include <array>
#include <fake/ActorGames.h>
#include <fake/PlaybackGames.h>
#include <fake/TransportGames.h>
#include <game/AdmissionWire.h>
#include <harness/TestHarness/Play/Session.h>
#include <map>
#include <network/LoopbackPort.h>
#include <vector>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(TransportGames, "Loot switches to the host when the visitor starts replacing the solo game",
                 "[transport][loot][req:features/items:E1]")
{
    Host();
    Dial(visitor);
    Choose(visitor);
    REQUIRE(guest.Callbacks());
    CHECK(guest.Callbacks()->loot.load() == LootWorld::Home);
    Until([&] { return visitor.files.loads == 1; });
    const auto arriving = visitor.native.input;
    REQUIRE(arriving);
    CHECK(arriving->loot.load() == LootWorld::Joining);
    CHECK_FALSE(arriving->CanAct());
    bool prepared = false;
    visitor.native.afterLoad = [&] {
        prepared = true;
        CHECK(arriving->loot.load() == LootWorld::Guest);
        CHECK_FALSE(arriving->CanAct());
    };
    Until([&] { return guest.InParty(); });
    REQUIRE(prepared);
    REQUIRE(guest.Callbacks());
    CHECK(guest.Callbacks() != arriving);
    CHECK(guest.Callbacks()->loot.load() == LootWorld::Guest);
    CHECK(host.Callbacks()->loot.load() == LootWorld::Home);
}

TEST_CASE_METHOD(TransportGames, "Two games send a pickup through the real ENet listener and the host inbox",
                 "[transport][req:general/own-game-first:R2][req:features/session:R4]")
{
    const bool atHost = GENERATE(true, false);
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
    there.bag[plainMug] = 4;
    Connect();
    const auto& taker = atHost ? host : guest;
    REQUIRE(taker.Callbacks());
    taker.Callbacks()->pickups.Post(cup);
    Until([&] { return !here.objects.at(cup) && !there.objects.at(cup); });
    CHECK_FALSE(here.objects.at(cup));
    CHECK_FALSE(there.objects.at(cup));
    CHECK(here.bag[plainMug] == (atHost ? 1 : 0));
    CHECK(there.bag[plainMug] == (atHost ? 4 : 5));
    CHECK(guest.Totals().SentBytes > 0);
    CHECK(guest.Totals().ReceivedBytes > 0);

    guest.Close();
    Until([&] { return host.Playing()->HostItems()->JoinOrder().size() == 1; });
    CHECK(host.Playing()->HostItems()->JoinOrder().size() == 1);
}

TEST_CASE_METHOD(TransportGames, "A different load order cannot bind a sender or receive the host inventory",
                 "[transport][req:features/session:R6]")
{
    auto changed = install;
    changed.plugins.ModList.push_back({"Other.esp", 1, false});
    auto& other = Add(std::move(changed));
    auto& incompatible = other.net;
    Host();
    Dial(other);
    Until([&] { return incompatible.Closed(); });
    CHECK(incompatible.Problem().find("Other.esp") != std::string::npos);
    CHECK_FALSE(incompatible.Offer());
    CHECK(local.files.saves == 0);
    CHECK(other.files.loads == 0);
    CHECK_FALSE(incompatible.Connecting());
    CHECK_FALSE(incompatible.Playing());
    CHECK(host.Playing()->HostItems()->JoinOrder().size() == 1);
}

// The two-guest race from loose_item_flows.cpp. Reverse receipt order and keep the actual ENet connection.
TEST_CASE_METHOD(TransportGames,
                 "Two guests reach for one numbered stack. The first gets it and a late arrival clears it",
                 "[transport][loose][req:features/items:R2][req:general/own-game-first:R2]")
{
    const bool reverse = GENERATE(false, true);
    StackKey heirloom{mug};
    heirloom.owner = ItemId{0x111};
    heirloom.name = "Old Friend";
    heirloom.health = 1.4f;
    heirloom.charge = 79.f;
    heirloom.enchantment = ItemId{0x1234};
    auto& other = Add(install);
    auto& left = there;
    auto& right = other.items;
    here.objects[cup] = true;
    here.stacks[cup] = {heirloom, 2};
    Host();
    Dial(visitor);
    Dial(other);
    Choose(visitor);
    Choose(other);
    Until([&] { return guest.InParty() && other.net.InParty(); });
    REQUIRE(host.Playing()->HostItems()->JoinOrder().size() == 3);
    for (const auto* player : {&visitor, &other})
    {
        const auto id = player->net.Playing()->Items().Status()->player;
        const auto record = host.Playing()->PlayingCharacter(id);
        REQUIRE(record);
        CHECK(record->account == player->account);
    }
    REQUIRE(left.objects.at(cup));
    REQUIRE(right.objects.at(cup));
    auto& winner = reverse ? other.net : guest;
    auto& loser = reverse ? guest : other.net;
    REQUIRE(winner.Callbacks());
    REQUIRE(loser.Callbacks());
    winner.Callbacks()->pickups.Post(cup);
    winner.Update(++now);
    host.Update(now);
    loser.Callbacks()->pickups.Post(cup);
    loser.Update(now);
    Until([&] { return !left.objects.at(cup) && !right.objects.at(cup) && !here.objects.at(cup); });
    CHECK((reverse ? right : left).pickups == std::vector{Quantity{heirloom, 2}});
    CHECK((reverse ? left : right).pickups.empty());
    CHECK(here.pickups.empty());
    CHECK(left.bag[heirloom] + right.bag[heirloom] == 2);
    CHECK_FALSE(here.objects.at(cup));
    CHECK_FALSE(left.objects.at(cup));
    CHECK_FALSE(right.objects.at(cup));
    auto& arrival = Add(install);
    auto& late = arrival.items;
    arrival.native.afterLoad = [&] {
        REQUIRE_FALSE(late.objects.at(cup));
        // A stale reference surfaces as the native world finishes loading, before the co-save is installed.
        late.objects[cup] = true;
    };
    Dial(arrival);
    Choose(arrival);
    Until([&] { return arrival.net.InParty(); });
    REQUIRE(arrival.net.Playing());
    REQUIRE(arrival.files.loads == 1);
    REQUIRE(host.Playing()->HostItems()->JoinOrder().size() == 4);
    CHECK_FALSE(late.objects.at(cup));
    CHECK(late.deletes == 1);
    CHECK(late.pickups.empty());
    CHECK(late.bag.empty());
}

TEST_CASE_METHOD(TransportGames, "Closing a host retires its callback queue and disconnects the other game",
                 "[transport][req:features/session:R5]")
{
    there.bag[plainMug] = 4;
    Connect();
    const auto old = host.Callbacks();
    host.Close();
    REQUIRE_FALSE(host.Callbacks());
    Until([&] { return guest.Closed(); });
    CHECK_FALSE(guest.Playing());
    CHECK_FALSE(guest.Callbacks());
    REQUIRE(host.Closed());
    Host(WorldId{7});
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
    old->pickups.Post(cup);
    for (int frame = 0; frame < 3; ++frame)
        Step();
    CHECK(here.pickups.empty());
    CHECK(here.objects.at(cup));
}

TEST_CASE("Local sessions distinguish hosting, importing and creating a character",
          "[harness][transport][infrastructure]")
{
    using TestHarness::ParseSession;
    using TestHarness::SessionRequest;
    const std::string id = "0123456789abcdef0123456789abcdef";
    CHECK(ParseSession(id) == SessionRequest{});
    CHECK(ParseSession(id + " join 65535") == SessionRequest{65535});
    CHECK(ParseSession(id + " create 1") == SessionRequest{1, std::nullopt});
    CHECK(ParseSession(id + " transfer") == SessionRequest{});
    CHECK(ParseSession(id + " transfer join 42") == SessionRequest{42});
    CHECK(ParseSession(id + " transfer create 42") == SessionRequest{42, std::nullopt});
    CHECK(ParseSession(id + " join 42 pick host 7") == SessionRequest{42, CharacterSourceRow::Host, CharacterId{7}});
    CHECK(ParseSession(id + " join 42 pick local 8") == SessionRequest{42, CharacterSourceRow::Local, CharacterId{8}});
    for (const auto* bad : {"join 42 pick host", "join 42 pick host 0", "join 42 pick local  7",
                            "join 42 pick local 7x", "join 42 pick local 18446744073709551616", "join 42 pick new 7",
                            "create 42 pick local 7"})
        CHECK_FALSE(ParseSession(id + " " + bad));
    CHECK_FALSE(ParseSession(id + " transferX"));
    CHECK_FALSE(ParseSession("garbage"));
    CHECK_FALSE(ParseSession(id + " host"));
    CHECK_FALSE(ParseSession(id + " create join 42"));
    CHECK_FALSE(ParseSession(id + " join create 42"));
    for (const auto* action : {" join", " create"})
    {
        const auto request = id + action;
        CHECK_FALSE(ParseSession(request));
        CHECK_FALSE(ParseSession(request + " "));
        CHECK_FALSE(ParseSession(request + " 65537"));
        CHECK_FALSE(ParseSession(request + " -1"));
        CHECK_FALSE(ParseSession(request + " 0"));
        CHECK_FALSE(ParseSession(request + " 12x"));
        CHECK_FALSE(ParseSession(request + " 42 extra"));
    }
}

TEST_CASE("The harness creates once and keeps the created row on a fresh offer",
          "[harness][transport][infrastructure]")
{
    std::vector<PickRow> rows{{{CharacterId{7}, "Alex", 1}, CharacterSourceRow::Current}};
    const auto offer = DescribeJoin({.room = RoomState::Connected, .hasOffer = true, .rows = rows, .revision = 2});
    TestHarness::SessionPicker ordinary;
    CHECK(ordinary.Next(offer).character == rows.front());

    TestHarness::SessionPicker create({42, std::nullopt});
    CHECK(create.Next(DescribeJoin({.room = RoomState::Connected})).action == JoinAction::Ignore);
    const auto click = create.Next(offer);
    CHECK(click.action == JoinAction::Create);
    CHECK(click.revision == offer.revision);
    CHECK(create.Next(offer).action == JoinAction::Ignore);
    CHECK(create.Next(DescribeJoin({.creating = true})).action == JoinAction::Ignore);
    rows.push_back({{CharacterId{8}, "Alex", 1}, CharacterSourceRow::Created});
    const auto fresh = DescribeJoin({.room = RoomState::Connected, .hasOffer = true, .rows = rows, .revision = 5});
    const auto pick = create.Next(fresh);
    CHECK(pick.action == JoinAction::Choose);
    CHECK(pick.revision == fresh.revision);
    CHECK(pick.character == rows.back());
}

TEST_CASE("A returning player is picked by character and source even after a refreshed offer",
          "[harness][transport][req:features/session:R2]")
{
    const CharacterId id{8};
    const PickRow saved{{id, "Alex", 5}, CharacterSourceRow::Host};
    const PickRow local{{id, "Alex", 16}, CharacterSourceRow::Local};
    std::vector<PickRow> rows{{{CharacterId{4}, "Alex", 5}, CharacterSourceRow::Host}, local, saved};
    const auto offer = [&] {
        return DescribeJoin({.room = RoomState::Connected, .hasOffer = true, .rows = rows, .revision = 6});
    };
    TestHarness::SessionPicker returning({42, CharacterSourceRow::Host, id});
    TestHarness::SessionPicker portable({42, CharacterSourceRow::Local, id});
    CHECK(returning.Next(offer()).character == saved);
    CHECK(portable.Next(offer()).character == local);
    std::ranges::reverse(rows);
    CHECK(returning.Next(offer()).character == saved);
    rows.erase(rows.begin());
    CHECK(returning.Next(offer()).action == JoinAction::Ignore);
    CHECK(portable.Next(offer()).character == local);
}

TEST_CASE_METHOD(TransportGames, "A reference load wakes the winner after an ENet grant without a second pickup",
                 "[transport][req:general/own-game-first:R2]")
{
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
    there.bag[plainMug] = 4;
    Connect();
    guest.BetweenFrames();
    guest.Callbacks()->pickups.Post(cup);
    guest.Update(++now);
    // The reference unloads after the tap has captured the local stack.
    there.objects.erase(cup);
    Until([&] {
        const auto view = guest.Playing()->Items().Status();
        return !here.objects.at(cup) && view->objects.contains(cup) && !view->objects.at(cup).present;
    });
    Step(); // The granted pickup has observed the missing reference.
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

TEST_CASE_METHOD(TransportGames, "A new native world discards grants before the next between-frame call",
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

TEST_CASE_METHOD(TransportGames, "Admission preserves a local inventory change and queues the tap behind it",
                 "[transport][loose][req:features/items:R2]")
{
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
    here.bag[plainMug] = there.bag[plainMug] = 4;
    Host();
    Dial(visitor);
    REQUIRE(guest.Connecting());
    const bool atHost = GENERATE(true, false);
    auto& taker = atHost ? host : guest;
    auto& inventory = atHost ? here : there;
    const int changed = GENERATE(2, 6);
    const StackKey extra{ItemId{127}};
    if (atHost)
    {
        // The first native inventory read gates input from the already running host.
        host.Callbacks()->pickups.Post(cup);
        here.reader = true;
        Choose(visitor);
        Until([&] { return guest.Playing() != nullptr; });
    }
    else
    {
        // A guest can queue a tap in the installed world while still awaiting the host's Ready.
        Choose(visitor);
        Until([&] { return guest.Playing() && guest.Playing()->Entry().phase == EntryPhase::Installed; });
        REQUIRE_FALSE(guest.InParty());
        guest.Callbacks()->pickups.Post(cup);
        Until([&] { return guest.InParty(); });
        there.reader = true;
        guest.Callbacks()->changed.Post(mug);
        guest.Callbacks()->changed.Post(extra.base);
    }
    inventory.bag[plainMug] = changed;
    inventory.bag[extra] = 3;
    for (int frame = 0; frame < 60; ++frame)
        Step();
    REQUIRE(guest.Playing());
    CHECK(inventory.pickups.empty());
    inventory.reader = false;
    Until([&] {
        if (!guest.InParty() || inventory.pickups.empty())
            return false;
        const auto player = taker.Playing()->Items().Status()->player;
        return host.Playing()->HostItems()->CountStack(player, plainMug) == changed + 1 &&
               host.Playing()->HostItems()->CountStack(player, extra) == 3;
    });
    const auto view = taker.Playing()->Items().Status();
    CHECK(inventory.adjustments == 0);
    CHECK(inventory.pickups == std::vector{Quantity{plainMug, 1}});
    CHECK(inventory.bag.at(plainMug) == changed + 1);
    CHECK(view->CountStack(plainMug) == changed + 1);
    CHECK(host.Playing()->HostItems()->CountStack(view->player, plainMug) == changed + 1);
    CHECK(host.Playing()->HostItems()->CountStack(view->player, extra) == 3);
}

TEST_CASE_METHOD(TransportGames, "A native grip is claimed once and a tap takes the held object out of the other hand",
                 "[transport][physics][req:features/physics:R2]")
{
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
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

TEST_CASE_METHOD(TransportGames, "A missing host reference releases an unregistered hand without deleting the item",
                 "[transport][physics][req:features/physics:R2]")
{
    there.bag[plainMug] = 4;
    Connect();
    there.objects[cup] = true;
    there.stacks[cup] = {plainMug, 1};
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

TEST_CASE_METHOD(TransportGames, "Regrabbing the same cup survives the previous grant and drop",
                 "[transport][physics][req:features/physics:R2]")
{
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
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

TEST_CASE_METHOD(TransportGames, "The other game follows the carried cup and keeps the last position on release",
                 "[transport][physics][req:features/physics:R1]")
{
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
    there.bag[plainMug] = 4;
    Connect();
    const bool hostHolds = GENERATE(true, false);
    auto& holder = hostHolds ? here : there;
    auto& remote = hostHolds ? there : here;
    // Every write the other game makes, at this fixture's time (1 ms a step, both games on one clock).
    struct Shown
    {
        uint64_t at{};
        FakeInventory::Write write;
    };
    std::vector<Shown> shown;
    std::map<uint64_t, Pose> hand; // The holder's cup each step.
    const auto run = [&](int aSteps) {
        for (int step = 0; step < aSteps; ++step)
        {
            const auto before = remote.bodyWrites.size();
            Step();
            hand[now] = holder.positions.at(cup);
            for (auto i = before; i < remote.bodyWrites.size(); ++i)
                shown.push_back({now, remote.bodyWrites[i]});
        }
    };
    // Each change shows the step the copy's clock (60 ms behind) reaches the holder's frame that made it.
    // The previous placement wrote on arrival, within the old wait: 40 steps, then 20, 40 and 40.
    constexpr uint64_t kDelay = 60;
    holder.held = cup;
    holder.positions[cup] = {cup, {}, 0, 10, 20, 30};
    const auto grabbed = now + 1;
    run(kDelay + 40);
    REQUIRE(remote.positions.contains(cup));
    remote.Gravity(cup);
    CHECK(remote.positions.at(cup).z == 30);
    holder.positions[cup].rotation = {0, 0, 1, 0};
    const auto turned = now + 1;
    run(kDelay + 20);
    holder.positions[cup].x = 27;
    const auto moved = now + 1;
    run(kDelay + 40);
    holder.positions[cup].x = 42;
    holder.held.reset();
    const auto released = now + 1;
    run(kDelay + 40);

    // One write a change, at its deadline, none early and none for a cup at rest.
    REQUIRE(shown.size() == 4);
    const std::array deadlines{grabbed + kDelay, turned + kDelay, moved + kDelay, released + kDelay};
    for (size_t i = 0; i < shown.size(); ++i)
    {
        CAPTURE(i, shown[i].at, deadlines[i]);
        CHECK(shown[i].at == deadlines[i]);
        // The holder's cup at the copy's presentation tick.
        const auto& was = hand.at(shown[i].at - kDelay);
        const auto& pose = shown[i].write.pose;
        CHECK((pose.x == was.x && pose.y == was.y && pose.z == was.z && pose.rotation == was.rotation));
        CHECK(shown[i].write.held == (i < 3));
    }
    CHECK_FALSE(remote.supported.contains(cup));
    CHECK(holder.placements == 0);
    CHECK_FALSE(host.Playing()->Items().Status()->objects.at(cup).grip);
}

TEST_CASE_METHOD(TransportGames, "Equip, use and drop update the host copy once readers let go",
                 "[transport][loose][req:features/items:R2]")
{
    here.bag[plainMug] = there.bag[plainMug] = 4;
    Connect();
    REQUIRE(there.adjustments == 0);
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

TEST_CASE_METHOD(TransportGames, "Changing hands before the first reply keeps the newly grabbed plate",
                 "[transport][physics][req:general/own-game-first:R4]")
{
    for (const auto id : {cup, plate})
    {
        here.objects[id] = true;
        here.stacks[id] = {plainMug, 1};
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

TEST_CASE_METHOD(TransportGames, "A remote carry waits for unloaded references and retires disabled ones",
                 "[transport][physics][req:features/physics:R1]")
{
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
    there.bag[plainMug] = 4;
    const bool disabled = GENERATE(true, false);
    Connect();
    REQUIRE(there.objects.at(cup));
    if (disabled)
        there.objects[cup] = false;
    else
        there.objects.erase(cup);
    here.held = cup;
    here.positions[cup] = {cup, {}, 0, 7, 2, 9};
    const auto grabbed = now + 1; // The carrier's first held frame.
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
        // 1 ms a step. The copy shows the carry when its clock, 60 ms behind, reaches the carrier's first
        // held frame. The cup appeared before that; the previous placement wrote on appearance, within 10.
        const auto deadline = grabbed + 60;
        REQUIRE(now < deadline);
        while (now < deadline - 1)
        {
            Step();
            CHECK(there.placements == 0);
        }
        Step();
        REQUIRE(now == deadline);
        CHECK(there.placements == 1);
        for (int i = 0; i < 10; ++i)
            Step();
        CHECK(there.placements == 1); // Nothing more for a still carry.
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

TEST_CASE_METHOD(
    TransportGames, "The native frame path shows the other player, carries movement to rest and retires the copy",
    "[transport][copies][req:general/arriving-later:R1][req:general/close-enough:R1][req:features/movement:R1]")
{
    auto& home = local.copies;
    auto& away = visitor.copies;
    auto& hostPlayback = local.playback;
    auto& guestPlayback = visitor.playback;
    home.player = Dressed({});
    away.player = Dressed({});
    away.player->looks.name = "Guest";
    hostPlayback.player = Location{SubjectId{10}, 1};
    guestPlayback.player = Location{SubjectId{10}, 100};
    guestOffset = 120000;
    Host();
    Dial(visitor);
    Choose(visitor);
    const auto advance = [&](int aFrames) {
        for (int i = 0; i < aFrames; ++i)
        {
            local.Frame(now);
            visitor.Frame(now + guestOffset);
            now += 20;
        }
    };
    const bool leaveOnFirstCopy = GENERATE(true, false);
    CAPTURE(leaveOnFirstCopy);
    if (leaveOnFirstCopy)
    {
        away.hasProcess = false;
        Until([&] { return !away.actors.empty(); });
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
    Until([&] { return guest.InParty(); });
    REQUIRE(visitor.files.loads == 1);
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
    REQUIRE(hostPlayback.positions.at(other.actor) == *guestPlayback.player);
    REQUIRE(host.Playing()->Movement().Current(other.actor));
    CHECK(host.Playing()->Movement().Current(other.actor)->resting);
    const auto calls = home.calls.size();
    const ActorKey key{world, other, 20, 2, 3, 4};
    guestPlayback.local[other.actor] = key;
    auto point = Loop(1, now + guestOffset);
    point.next.stream.body = other;
    const auto sent = guest.Totals().SentBytes;
    guestPlayback.Emit(key, point);
    guestPlayback.Emit(key, {point.next, {Event(31), StepAt(point.tick + 60)}});
    advance(30);
    CHECK(hostPlayback.restores == std::vector{point});
    CHECK(guest.Totals().SentBytes > sent);
    CHECK(host.Totals().SentBytes > 0);
    CHECK(hostPlayback.events.size() == 1);
    CHECK(home.calls.size() == calls);
    for (int i = 0; i < 45; ++i)
    {
        guestPlayback.player->x += 3;
        guestPlayback.player->yaw += 0.01f;
        advance(1);
    }
    CHECK(hostPlayback.positions.at(other.actor).x > 150);
    guestPlayback.player->grounded = false;
    guestPlayback.player->z += 35;
    advance(10);
    CHECK(hostPlayback.positions.at(other.actor).z == 35);
    guestPlayback.player = Location{SubjectId{12}, -180, 80, 125, 2.1f};
    away.player->hands = {};
    away.player->inventory.clear();
    advance(50);
    CHECK(hostPlayback.positions.at(other.actor) == *guestPlayback.player);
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

TEST_CASE("Admission rejects a partial game installation and data trailing a valid one",
          "[network][session][transport][req:features/session:R6]")
{
    const Payloads::Hello hello{.install = {.build = "Steam"}};
    const auto sent = Wire::ToBytes(hello);
    std::vector<uint8_t> bytes(sent.begin(), sent.end());
    Payloads::Hello decoded;
    REQUIRE(Admission::Read(bytes, decoded));
    CHECK(decoded == hello);

    bytes.push_back(0);
    CHECK_FALSE(Admission::Read(bytes, decoded));
    bytes.resize(sent.size() - 1);
    CHECK_FALSE(Admission::Read(bytes, decoded));

    // Protocol 60 reads the holder, taken and quest messages differently, so its game is turned away.
    auto older = hello;
    older.version = 60;
    const auto old = Wire::ToBytes(older);
    CHECK_FALSE(Admission::Read(std::vector<uint8_t>(old.begin(), old.end()), decoded));
    bytes.assign(sent.begin(), sent.end());
    CHECK(Admission::Read(bytes, decoded));

    // Reject the length of a missing build string before resizing it.
    for (const uint64_t length : {uint64_t{100}, uint64_t{65536}, uint64_t{1} << 40})
    {
        Wire::Buffer buffer;
        Wire::Buffer::Writer writer(&buffer);
        Wire::Write(writer, kProtocol);
        Wire::Serialization::WriteVarInt(writer, length);
        const auto request = std::span{buffer.GetData(), writer.Size()};
        CHECK_FALSE(Admission::Read(request, decoded));
        CHECK(decoded.install.build.empty());
    }
}

TEST_CASE_METHOD(TransportGames, "Unseated traffic cannot speak or interrupt a playing guest on the host listener",
                 "[network][session][transport][req:features/session:R6]")
{
    const auto attempt = GENERATE(0, 1, 2); // unknown account, invalid install length, offered but never seated
    here.objects[cup] = true;
    here.stacks[cup] = {plainMug, 1};
    Connect();
    const auto seats = host.Playing()->HostItems()->JoinOrder();
    const std::vector<PlayerId> roster(seats.begin(), seats.end());
    static_cast<void>(host.Playing()->Tools().DrainChat());
    static_cast<void>(guest.Playing()->Tools().DrainChat());

    auto link = Net::MakeLink();
    const auto source = link->ListenLocal(1);
    REQUIRE(source);
    if (attempt != 0)
        REQUIRE(accounts.emplace(source, visitor.account + 1).second);
    const auto peer = link->Connect(Net::LoopbackAddress(port));
    REQUIRE(peer);
    const auto wait = [&](Net::LinkEvent::Kind aKind) {
        bool seen{};
        Until([&] {
            Net::LinkEvent event;
            while (!seen && link->Poll(event))
                seen = event.Type == aKind;
            return seen;
        });
    };
    wait(Net::LinkEvent::Kind::kConnect);
    const auto send = [&](const std::string& aBytes) {
        REQUIRE(link->Send(peer, aBytes.data(), static_cast<uint32_t>(aBytes.size()), true));
        link->Flush();
    };
    if (attempt == 2)
    {
        send(Wire::ToBytes(Payloads::Hello{.install = install}));
        wait(Net::LinkEvent::Kind::kReceive);
    }
    Wire::Buffer buffer;
    Wire::Buffer::Writer writer(&buffer);
    if (attempt == 1)
    {
        Wire::Write(writer, kProtocol);
        Wire::Serialization::WriteVarInt(writer, uint64_t{1} << 40);
    }
    else
    {
        Wire::Write(writer, world);
        RequestChatLine chat;
        chat.text = "not seated";
        chat.Serialize(writer);
    }
    send(buffer.ToString(writer.Size()));
    wait(Net::LinkEvent::Kind::kDisconnect);
    REQUIRE(host.InParty());
    REQUIRE(guest.InParty());
    CHECK(std::ranges::equal(host.Playing()->HostItems()->JoinOrder(), roster));
    for (auto* game : {host.Playing(), guest.Playing()})
        for (const auto& line : game->Tools().DrainChat())
            CHECK(line.text != "not seated");
    guest.Callbacks()->pickups.Post(cup);
    Until([&] { return there.bag[plainMug] == 1 && !here.objects.at(cup); });
    CHECK(here.bag[plainMug] == 0);
}
