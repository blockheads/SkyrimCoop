#include <fake/FakeJustice.h>
#include <game/GameInput.h>
#include <join/Images.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(CrimeGames, "The inn owns a placed item without its own owner when a guest takes it",
                 "[crime][loose][cell-owner][req:features/crime:R1]")
{
    constexpr SubjectId coin{0x9e63d};
    constexpr ItemId innFaction{0x8440a};
    const auto member = GENERATE(false, true);
    const auto faction = member ? innFaction : ItemId{};
    const Quantity gold{StackKey{kGold}, 1};
    for (auto* side : {&home, &guest})
    {
        side->items.objects[coin] = true;
        side->items.stacks[coin] = gold;
        side->items.placed[coin] = {.cell = innFaction};
    }
    guest.items.faction = faction;
    home.law.detection[second.actor] = 50;
    REQUIRE(guest.game.Items().PickUp(coin));
    Frame();
    CHECK(guest.items.pickups == std::vector{gold});
    CHECK(guest.law.thefts.empty());
    if (member)
    {
        CHECK(home.law.thefts.empty());
        return;
    }
    REQUIRE(home.law.thefts.size() == 1);
    CHECK(home.law.thefts.front().player == second);
    CHECK(home.law.targets == std::vector<TheftTarget>{{static_cast<uint32_t>(coin), innFaction}});
    home.law.Respond();
    Frame();
    CHECK(guest.law.lines == std::vector<BountyLine>{{holdFaction, 19}});
}

TEST_CASE_METHOD(CrimeGames, "The keeper saw the guest at pickup even if that player left before the alarm",
                 "[world][crime][loose][witness][req:features/crime:R1][req:party/the-partys:R6]")
{
    Join();
    home.law.detection[second.actor] = 60;
    Take();
    REQUIRE(home.law.thefts.size() == 1);
    CHECK(home.law.thefts.front().player == second);
    CHECK(home.law.thefts.front().stack == Quantity{Stolen(), 1});
    CHECK(bags.CountStack(ben, Stolen()) == 1);
    CHECK(guest.law.thefts.empty());
    home.law.detection.clear();
    host.Leave(ben);
    guests.erase(guests.begin());
    home.law.Respond();
    Frame();
    CHECK(home.law.lines == std::vector<BountyLine>{{holdFaction, 19}});
    CHECK(other.law.lines == home.law.lines);
    CHECK(other.law.state == home.law.state);
}

TEST_CASE_METHOD(CrimeGames, "A guest allowed by the owner takes freely even if the host would steal",
                 "[crime][loose][req:features/crime:R1]")
{
    home.items.forbidden.insert(cup);
    Take(false);
    CHECK(home.law.thefts.empty());
    CHECK_FALSE(home.items.objects.at(cup));
    CHECK(bags.CountStack(ben, Stolen()) == 1);
}

TEST_CASE_METHOD(CrimeGames, "Only a granted take sounds the alarm, without a second guest message",
                 "[crime][loose][req:features/crime:R1]")
{
    const auto item = Stolen();
    bags.Place({cup, item, true});
    for (auto* side : {&home, &guest})
    {
        side->items.objects[cup] = true;
        side->items.stacks[cup] = {item, 1};
    }
    guest.items.forbidden.insert(cup);
    guest.items.stacks[cup].count = 2;
    Tap(guest.game);
    Frame();
    REQUIRE(home.law.thefts.empty());
    guest.items.stacks[cup].count = 1;
    Tap(guest.game);
    Tap(guest.game);
    guest.Step(now + 2000);
    for (auto& packet : guest.game.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    // The guest does not receive the grant or send anything else while the host retires the reference.
    for (int step = 0; step < 4; ++step)
        home.Step(now += 50);
    CHECK(guest.items.pickups.empty());
    REQUIRE(home.law.thefts.size() == 1);
    CHECK(home.law.thefts.front().player == second);
    CHECK_FALSE(home.items.objects.at(cup));
}

TEST_CASE_METHOD(CrimeGames, "Another player in sight cannot expose a hidden guest or revive a dropped crime",
                 "[crime][witness][req:features/crime:R1]")
{
    home.law.detection[first.actor] = 50;
    home.law.detection[second.actor] = -18;
    Take();
    REQUIRE(home.law.pending);
    REQUIRE(home.law.input->Pending(FakeJustice::keeperProcess, home.law.pending, FakeJustice::keeperHandle).decision ==
            WitnessDecision::Drop);
    home.law.detection[second.actor] = 100;
    home.law.Respond();
    Frame();
    CHECK_FALSE(home.law.pending);
    CHECK(home.law.lines.empty());
    CHECK(guest.law.lines.empty());
    CHECK(guest.law.state == PartyCrime{});
}

TEST_CASE_METHOD(CrimeGames, "The hold restores a pardoned guest and keeps each live report separate from the snapshot",
                 "[world][crime][req:party/the-partys:R6][req:general/once:R1]")
{
    home.law.Report(25);
    home.law.Report(25);
    Frame();
    CHECK(guest.law.lines == home.law.lines);
    REQUIRE(guest.law.lines.size() == 2);
    Join();
    CHECK(other.law.state == home.law.state);
    CHECK(other.law.lines.empty());
    home.law.Write({});
    Frame();
    guest.law.Write({{{holdFaction, 3, 0, 99, 11, true}}, 1});
    Frame();
    CHECK(guest.law.state == PartyCrime{});
    CHECK(other.law.state == PartyCrime{});
    CHECK(guest.law.lines.size() == 2);
}

TEST_CASE_METHOD(CrimeGames, "A mismatched chest charges theft only for the exact stack the host still holds",
                 "[loot][container-transfer][crime][req:features/items:E2][req:features/crime:R1]")
{
    const StackKey plain{Stolen().base};
    auto extra = plain;
    extra.health = 1.2f;
    auto& stock = home.holders.objects.at(strongbox.form).items;
    stock[plain] = 3;
    guest.holders.objects.at(strongbox.form).items = {{plain, 3}, {extra, 1}};
    guest.holders.refuse = true;
    GameInput input;
    input.playing = true;
    input.loot = LootWorld::Guest;
    input.OpenHolder({strongbox});
    input.Deliver(guest.game, true);
    Frame();

    const auto steal = [&](const StackKey& aItem, int32_t aCount) {
        REQUIRE(input.CanTransfer(strongbox.handle));
        input.holders.Post({strongbox, HolderMove{HolderActions::Steal, {aItem, aCount}}});
        input.Deliver(guest.game, true);
        Frame();
    };
    steal(extra, 1);
    CHECK(guest.holders.notices == std::vector<std::string>{"That stack is no longer available."});
    CHECK(home.law.thefts.empty());
    CHECK(bags.CountItem(ben, plain.base) == 0);
    CHECK(stock == Bag{{plain, 3}});

    stock[plain] = 1; // An intervening change the guest has not seen.
    steal(plain, 3);
    REQUIRE(stock.empty());
    REQUIRE(guest.holders.objects.at(strongbox.form).items.at(plain) == 3);
    steal(plain, 3); // The stale local row is still visible.
    REQUIRE(home.law.thefts.size() == 1);
    CHECK(home.law.thefts.front().stack == Quantity{Stolen(), 1});
    CHECK(guest.law.thefts.empty());
    CHECK(guest.items.bag == Bag{{Stolen(), 1}});
    CHECK(bags.CountStack(ben, Stolen()) == 1);
    CHECK(guest.holders.mismatches.size() == 1);
}

TEST_CASE_METHOD(CrimeGames, "Only the successful theft from a holder is valued and only its thief returns it",
                 "[crime][container-transfer][theft-warning][req:features/crime:R1]")
{
    const StackKey plain{Stolen().base};
    home.holders.objects[strongbox.form].items[plain] = 2;
    guest.game.Holders().Use({strongbox});
    Frame();
    home.holders.refuse = true;
    guest.game.Holders().Use({strongbox, HolderMove{HolderActions::Steal, {plain, 4}}});
    Frame();
    REQUIRE(home.law.thefts.empty());
    home.holders.refuse = false;
    guest.game.Holders().Use({strongbox, HolderMove{HolderActions::Steal, {plain, 4}}});
    Frame();
    REQUIRE(home.law.thefts.size() == 1);
    CHECK(home.law.thefts.front().stack == Quantity{Stolen(), 2});
    REQUIRE(bags.CountStack(ben, Stolen()) == 2);
    Join({{Stolen(), 3}});
    home.law.Write({{}, 1});
    home.holders.reading = true;
    home.law.input->Confiscate({second, shopOwner, evidenceChest});
    Frame();
    CHECK(bags.CountStack(ben, Stolen()) == 2);
    home.holders.reading = false;
    home.holders.chunk = 1;
    Frame();
    CHECK(bags.CountStack(ben, Stolen()) == 0);
    CHECK(guest.items.CountStack(Stolen()) == 0);
    CHECK(bags.CountStack(cy, Stolen()) == 3);
    CHECK(home.holders.objects.at(evidenceChest.form).items.at(Stolen()) == 2);
    CHECK(other.law.state.warnings == 1);
    CHECK(guest.law.lines.empty());
}

TEST_CASE_METHOD(CrimeGames, "A successful pickpocket uses the leveled owner's original form on both games",
                 "[crime][pickpocket][container-transfer][req:features/crime:R1][req:general/once:R4]")
{
    constexpr uint32_t form = 0xff123456;
    const ItemId original{0x17045};
    const StackKey plain{Stolen().base};
    home.actors.population = std::vector<NpcObservation>{{form, 91, Dressed(guard)}};
    const int32_t count = GENERATE(1, 2);
    home.holders.objects[form] = {91, original, {{plain, count}}, true};
    Frame();
    const auto copy = guest.actors.actors.at(NpcSubject(form)).key;
    REQUIRE(copy.form != form);
    const HolderMenu pocket{copy.form, 92, true};
    guest.holders.objects[pocket.form] = {pocket.handle, ItemId{0xff987654}, {{plain, count}}, true};
    guest.game.Holders().Use({pocket});
    Frame();
    const bool caught = GENERATE(false, true);
    if (caught)
    {
        guest.law.input->Alarm({.player = second, .victim = copy.body});
        Frame();
        CHECK(home.law.pockets == std::vector{std::pair{second, copy.body}});
        CHECK(home.law.thefts.empty());
        CHECK(home.holders.objects.at(form).items == Bag{{plain, count}});
        CHECK(guest.holders.objects.at(pocket.form).items == Bag{{plain, count}});
        CHECK(bags.CountItem(ben, plain.base) == 0);
        CHECK(guest.items.CountStack(Stolen(original)) == 0);
        return;
    }
    guest.game.Holders().Use({pocket, HolderMove{HolderActions::Steal, {plain, 1}}});
    if (count == 1) // Another press cannot take from an empty pocket.
        guest.game.Holders().Use({pocket, HolderMove{HolderActions::Steal, {plain, 1}}});
    Frame();
    const auto remaining = count == 1 ? Bag{} : Bag{{plain, 1}};
    CHECK(home.holders.objects.at(form).items == remaining);
    CHECK(guest.holders.objects.at(pocket.form).items == remaining);
    CHECK(bags.CountStack(ben, Stolen(original)) == 1);
    CHECK(guest.items.CountStack(Stolen(original)) == 1);
    CHECK(home.law.thefts.empty());
    CHECK(home.law.pockets.empty());
}

TEST_CASE_METHOD(CrimeGames, "A guest's open pockets show the host's roll and the guest takes from it",
                 "[crime][pickpocket][container-transfer][item-menu][req:features/crime:R1][req:general/same-on-every-game:R2]")
{
    // guest-pickpockets-lucan 2026-12-19: the copy was filled, but its open list kept the copy's own roll.
    constexpr uint32_t form = 0x13487;
    const StackKey sweetRoll{ItemId{0x64B3D}}, ring{ItemId{0x64B43}}, gold{kGold};
    home.actors.population = std::vector<NpcObservation>{{form, 91, Dressed(guard)}};
    home.holders.objects[form] = {91, {}, {{sweetRoll, 2}, {gold, 7}}, true};
    Frame();
    const auto copy = guest.actors.actors.at(NpcSubject(form)).key;
    const HolderMenu pocket{copy.form, 92, true};
    guest.holders.objects[pocket.form] = {pocket.handle, {}, {{ring, 1}, {gold, 14}}, true};
    guest.holders.ShowMenu(pocket.form);
    guest.game.Holders().Use({pocket});
    Frame();
    REQUIRE(guest.holders.objects.at(pocket.form).items == home.holders.objects.at(form).items);
    guest.holders.UiPass();
    CHECK(guest.holders.menuList.rows == Bag{{sweetRoll, 2}, {gold, 7}});

    guest.game.Holders().Use({pocket, HolderMove{HolderActions::Steal, {sweetRoll, 1}}});
    Frame();
    guest.holders.UiPass();
    CHECK(home.holders.objects.at(form).items == Bag{{sweetRoll, 1}, {gold, 7}});
    CHECK(guest.holders.menuList.rows == Bag{{sweetRoll, 1}, {gold, 7}});
    auto carried = 0;
    for (const auto& [item, count] : guest.items.bag)
        if (item.base == sweetRoll.base)
            carried += count;
    CHECK(carried == 1);
    CHECK(bags.CountItem(ben, sweetRoll.base) == 1);
    guest.holders.HideMenu();
}

TEST_CASE_METHOD(CrimeGames, "A caught pickpocket reports a victim and a lock stops rolling at the first catch",
                 "[crime][pickpocket][req:features/crime:R1][req:features/crime:E6]")
{
    Join();
    home.law.catchOn = 2;
    guest.law.input->Alarm({.player = second, .victim = guard});
    for (int n = 0; n < 4; ++n)
        guest.law.input->Alarm({.player = second, .lock = 0x1a002, .opening = 11});
    Frame();
    CHECK(home.law.pockets == std::vector{std::pair{second, guard}});
    REQUIRE(home.law.checks.size() == 2);
    CHECK(home.law.checks.back().first == second);
    CHECK(guest.law.caught == std::vector<uint32_t>{11});
    CHECK(other.law.caught.empty());
    guest.law.input->Alarm({.player = second, .lock = 0x1a002, .opening = 12});
    Frame();
    CHECK(home.law.checks.size() == 3);
    CHECK(guest.law.caught == std::vector<uint32_t>{11, 12});
}

TEST_CASE("A guest's guard line spends the combined purse once and sends all stolen lists to the host chest",
          "[crime][dialogue][party-aggro][req:features/dialogue:R8][req:features/crime:R2]"
          "[req:party/party-payment:R1][req:party/party-payment:R2][req:general/once:R1]")
{
    const auto item = Stolen();
    const auto ring = Stolen(ItemId{0x56});
    CrimeGames games({{goldStack, 5}, {item, 2}, {ring, 1}}, {{goldStack, 1}, {item, 1}});
    games.Join({{goldStack, 5}, {item, 3}});
    auto& home = games.home;
    home.law.Report(11);
    home.menu.onSay = [&](const LineCause& aCause) {
        REQUIRE(aCause.player == ben);
        const auto view = games.host.ScriptInput()->View();
        REQUIRE(view->balances);
        REQUIRE(view->balances->gold == 11);
        home.law.input->Paid({11, {guard}});
        // 16120 moved the host list synchronously. The host native event is the only debit for it.
        home.items.bag.erase(item);
        games.host.Items().StackChanged(item.base);
        ++home.holders.objects[evidenceChest.form].items[item];
        home.law.input->Confiscate({{}, {}, evidenceChest});
        home.law.input->Confiscate({{}, {}, evidenceChest}); // A second pass over the same lists.
        home.law.Write({});
    };
    games.Arrest();
    REQUIRE(games.other.menu.screen.open);
    games.guest.Pick();
    games.other.Pick();
    games.Frame(20);
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(games.bags.CountItem(ana, kGold) == 0);
    CHECK(games.bags.CountItem(ben, kGold) == 1);
    CHECK(games.bags.CountItem(cy, kGold) == 1);
    CHECK(games.guest.items.CountStack(goldStack) == 1);
    CHECK(games.guest.law.state == PartyCrime{});
    CHECK(games.other.law.state == PartyCrime{});
    for (const auto id : {ana, ben, cy})
        CHECK(games.bags.CountStack(id, item) == 0);
    CHECK(games.bags.CountStack(ben, ring) == 0);
    CHECK(home.holders.objects.at(evidenceChest.form).items == Bag{{item, 6}, {ring, 1}});
    CHECK(home.law.failed.empty());
}

TEST_CASE_METHOD(CrimeGames, "Resisting an arrest leaves the crime in force when the guard starts fighting",
                 "[crime][dialogue][req:features/dialogue:R8][req:party/the-partys:R6]")
{
    home.law.Report(25);
    home.menu.onSay = [&](const LineCause&) { home.menu.fighting = true; };
    Arrest();
    home.Pick();
    Frame();
    CHECK(home.menu.picks.size() == 1);
    CHECK_FALSE(home.menu.screen.open);
    CHECK_FALSE(guest.menu.screen.open);
    REQUIRE(guest.law.state.holds.size() == 1);
    CHECK(guest.law.state.holds.front().nonViolent == 25);
    CHECK(guest.law.costs.empty());
}

TEST_CASE("Only a guest carries stolen goods into a fine with an untouched evidence chest",
          "[crime][req:features/crime:R2][req:party/party-payment:R1]")
{
    CrimeGames games({{Stolen(), 2}, {goldStack, 6}}, {{goldStack, 6}});
    auto& home = games.home;
    home.holders.untouched = evidenceChest.form;
    home.holders.reading = true;
    home.law.input->Paid({8, {}});
    home.law.input->Confiscate({{}, {}, evidenceChest});
    games.Frame();
    REQUIRE(home.holders.untouched == evidenceChest.form);
    REQUIRE(home.law.failed.empty());
    REQUIRE(games.bags.CountStack(ben, Stolen()) == 2);
    home.holders.reading = false;
    SECTION("The first deposit opens the chest")
    {
        games.Frame();
        CHECK(home.holders.untouched == 0);
        CHECK(games.bags.CountStack(ben, Stolen()) == 0);
        CHECK(games.guest.items.CountStack(Stolen()) == 0);
        CHECK(home.holders.objects.at(evidenceChest.form).items.at(Stolen()) == 2);
        CHECK(home.law.failed.empty());
        games.Join();
        CHECK(games.bags.CountStack(cy, Stolen()) == 0);
    }
    SECTION("A refused edit is counted once and leaves the original bag intact")
    {
        home.holders.refuse = true;
        games.Frame();
        CHECK(home.law.failed == std::vector<Quantity>{{Stolen(), 2}});
        CHECK(games.bags.CountStack(ben, Stolen()) == 2);
        CHECK(home.holders.objects.at(evidenceChest.form).items.empty());
    }
    CHECK(games.bags.CountItem(ana, kGold) == 2);
    CHECK(games.bags.CountItem(ben, kGold) == 2);
}

TEST_CASE("The jail marker and release carry every player and only serving costs skill progress",
          "[travel][crime][dialogue][req:features/crime:R2][req:features/travel:R1][req:features/"
          "dialogue:R8][req:features/crime:E4]")
{
    CrimeGames games({{Stolen(), 1}});
    games.Join({{Stolen(), 2}});
    auto& home = games.home;
    home.holders.untouched = evidenceChest.form;
    home.law.Report(111);
    const DialogueLine submit{0x267dd, 0xad7c7, 22, "I submit. Take me to jail."};
    const DialogueLine fine{0x267db, 0x267e0, 22, "Pay the bounty. (111 gold)"};
    home.menu.reading.lines = {{ben, submit}};
    home.menu.onSay = [&](const LineCause&) {
        home.law.input->Confiscate({{}, {}, evidenceChest});
        // 40438 consumes the marker in the same call that queues it. Only the landing is observed.
        home.travel.Stand(jail);
        games.host.Trips().Gate()->Moved({TravelGate::Step::Run});
    };
    games.Arrest();
    for (auto* peer : games.guests)
    {
        REQUIRE(peer->menu.screen.open);
        const auto& turn = peer->game.Conversations().Current();
        CHECK(turn.forced);
        CHECK(turn.speaker == guard);
        CHECK(turn.greeting == home.menu.reading.greeting);
        REQUIRE(peer->menu.drawn.size() == 1);
        CHECK(peer->menu.drawn.front().line.info == submit.info);
    }
    home.menu.reading.lines = {{ben, fine}, {ben, submit}};
    games.Frame();
    for (const auto* peer : games.guests)
    {
        REQUIRE(peer->menu.drawn.size() == 2);
        CHECK(peer->menu.drawn[0].line.info == fine.info);
        CHECK(peer->menu.drawn[1].line.info == submit.info);
    }
    games.guest.Pick(1);
    games.Frame(20);
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(home.menu.picks.front().info == submit.info);
    CHECK(home.menu.picks.front().player == ben);
    for (auto* peer : games.guests)
    {
        CHECK(peer->menu.picks.empty());
        CHECK(peer->items.CountStack(Stolen()) == 0);
    }
    for (const auto* side : {&home, &games.guest, &games.other})
    {
        REQUIRE(side->travel.Here() == jail);
        CHECK(side->law.costs.empty());
    }
    REQUIRE(home.holders.objects.at(evidenceChest.form).items.at(Stolen()) == 3);
    SECTION("Serve")
    {
        home.law.Serve(111);
        home.travel.Stand(inn);
        games.host.Trips().Gate()->Moved({TravelGate::Step::Run});
        games.Frame(20);
        for (const auto* side : {&home, &games.guest, &games.other})
        {
            CHECK(side->travel.Here() == inn);
            CHECK(side->law.costs == std::vector<int32_t>{111});
        }
    }
    SECTION("Escape")
    {
        games.other.travel.queue = QueuedMove{cave, 0, true};
        games.Frame(20);
        for (const auto* side : {&home, &games.guest, &games.other})
        {
            CHECK(side->travel.Here() == cave);
            CHECK(side->law.costs.empty());
        }
    }
}

TEST_CASE_METHOD(CrimeGames, "A shop keeper's unlock, closing and house ownership reach the other cell",
                 "[world][ownership][crime][req:party/the-partys:R8][req:features/crime:E3]")
{
    constexpr uint32_t cell = 0x165b3;
    auto& state = home.objects.At(cell).state;
    state.owner = 0x93b17;
    state.access = 0x40;
    host.Objects().Inputs()->Changed(cell, ObjectOwner | CellAccess);
    Frame();
    CHECK(guest.objects.At(cell).state.owner == state.owner);
    CHECK(guest.objects.At(cell).state.access == 0x40);
    state.access = 0x200;
    host.Objects().Inputs()->Changed(cell, CellAccess);
    Frame();
    CHECK(guest.objects.At(cell).state.access == 0x200);
    state.owner = 7;
    state.access = 0;
    host.Objects().Inputs()->Changed(cell, ObjectOwner | CellAccess);
    Frame();
    CHECK(guest.objects.At(cell).state.owner == 7);
    CHECK(guest.objects.At(cell).state.access == 0);
}

TEST_CASE("A posted sentence or fine prevents a save from capturing yesterday's purse",
          "[crime][save][req:features/crime:R2][req:party/party-payment:R4]")
{
    CrimeGames games({{goldStack, 4}}, {{goldStack, 2}});
    auto& host = games.host;
    const auto& law = games.home.law;
    REQUIRE(host.SavingRecords());
    SECTION("The payment has not reached the party yet")
    {
        law.input->Paid({4, {guard}});
    }
    SECTION("The evidence list is still in the native callback queue")
    {
        law.input->Confiscate({{}, {}, evidenceChest});
    }
    CHECK_FALSE(host.SavingRecords());
    CHECK_FALSE(host.SavePoint());
    games.Frame();
    CHECK(host.SavingRecords());
}

TEST_CASE_METHOD(CrimeGames, "Disconnecting between a pickup grant and its receipt cannot hide a seen theft",
                 "[crime][witness][loose][req:features/crime:R1][req:general/once:R3]")
{
    Join();
    home.law.detection[second.actor] = 34;
    for (auto* side : {&home, &guest})
    {
        side->items.objects[cup] = true;
        side->items.stacks[cup] = {Stolen(), 7};
    }
    guest.items.forbidden.insert(cup);
    Tap(guest.game);
    for (auto& packet : guest.game.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    host.UpdateAt(now += 50);
    REQUIRE(bags.CountStack(ben, Stolen()) == 7);
    REQUIRE(guest.items.pickups.empty());
    host.Leave(ben);
    guests.erase(guests.begin());
    host.BetweenFrames();
    REQUIRE(home.law.thefts.size() == 1);
    CHECK(home.law.thefts.front().player == second);
    CHECK(home.law.thefts.front().stack == Quantity{Stolen(), 7});
    home.law.Respond();
    Frame();
    CHECK_FALSE(home.items.objects.at(cup));
    CHECK(other.law.lines == std::vector<BountyLine>{{holdFaction, 19}});
    CHECK(other.law.state == home.law.state);
    CHECK(home.law.thefts.size() == 1);
}

TEST_CASE_METHOD(CrimeGames, "A witnessed theft adds one line to the thief and bystander even when the thief hides",
                 "[crime][witness][req:features/crime:R1][req:features/crime:E2][req:general/once:R2]")
{
    Join();
    home.law.detection[first.actor] = -18;
    home.law.detection[second.actor] = 34;
    Take();
    REQUIRE(home.law.pending);
    REQUIRE(home.law.input->Pending(FakeJustice::keeperProcess, home.law.pending, FakeJustice::keeperHandle).decision ==
            WitnessDecision::Seen);
    home.law.detection[second.actor] = -18;
    home.law.Respond();
    Frame(32);
    for (const auto* side : {&home, &guest, &other})
    {
        CHECK(side->law.lines == std::vector<BountyLine>{{holdFaction, 19}});
        CHECK(side->law.state == PartyCrime{{{holdFaction, 0, 19}}});
    }
}

TEST_CASE_METHOD(CrimeGames, "A witness waits for the unknown thief's own state and drops an unseen crime",
                 "[crime][witness][req:features/crime:R1][req:features/crime:E2][req:party/between-players:R7]")
{
    home.law.detection[first.actor] = 34;
    Take();
    REQUIRE(home.law.pending);
    for (int n = 0; n < 10; ++n)
    {
        home.law.Respond();
        Frame(1);
        REQUIRE(home.law.pending);
    }
    SECTION("The first result for the guest is hidden")
    {
        home.law.detection[second.actor] = -18;
    }
    SECTION("The unknown guest is no longer there")
    {
        host.Leave(ben);
        guests.clear();
        Frame();
    }
    SECTION("Only now does the keeper see the guest")
    {
        home.law.detection[second.actor] = 50;
    }
    home.law.Respond();
    Frame();
    CHECK_FALSE(home.law.pending);
    CHECK(home.law.state == PartyCrime{});
    CHECK(home.law.lines.empty());
}

TEST_CASE("A guest leaving a fine owes its share and only the evidence the host actually receives",
          "[crime][save][req:features/crime:R2][req:general/once:R4][req:party/party-payment:R1]")
{
    auto stolen = Stolen();
    stolen.health = 1.2f;
    stolen.name = "Orgnar's blade";
    const StackKey plain{stolen.base};
    CrimeGames games({{stolen, 3}, {plain, 1}, {goldStack, 10}}, {{goldStack, 8}});
    auto& home = games.home;
    auto& host = games.host;
    auto& box = home.holders.objects.at(evidenceChest.form);
    REQUIRE(host.SavingRecords());
    home.holders.reading = true;
    home.holders.chunk = 1;
    home.law.input->Paid({8, {}});
    home.law.input->Confiscate({{}, {}, evidenceChest});
    const auto leave = [&] {
        host.Leave(ben);
        games.guests.clear();
    };
    SECTION("The disconnect reaches the game before its next update")
    {
        leave();
    }
    SECTION("The native reader held all the lists at disconnect")
    {
        games.Frame();
        leave();
    }
    SECTION("The first native insertion announces the disconnect")
    {
        home.holders.duringWrite = [&] {
            if (home.holders.writes == 1)
            {
                leave();
                home.holders.reading = true;
            }
        };
        home.holders.reading = false;
        games.Frame();
        REQUIRE(box.items.at(stolen) == 1);
    }
    games.Frame();
    REQUIRE_FALSE(home.actors.Deleting()); // Only the evidence reader still holds this save.
    CHECK_FALSE(host.SavingRecords());
    const auto character = static_cast<CharacterId>(second.actor);
    CHECK_FALSE(host.CanReceivePlayer(character));
    CHECK(host.CanReceivePlayer(static_cast<CharacterId>(third.actor)));
    CHECK(games.bags.CountItem(ana, kGold) == 4);
    home.holders.reading = false;
    games.Frame();
    REQUIRE(home.law.failed.empty());
    CHECK(box.items == Bag{{stolen, 3}});
    CHECK(host.CanReceivePlayer(character));
    const auto bytes = host.SavingRecords();
    REQUIRE(bytes);
    const auto saved = ReadRecords(*bytes);
    REQUIRE(saved);
    const auto guest = std::ranges::find(saved->characters, second, &Character::body);
    REQUIRE(guest != saved->characters.end());
    CHECK(guest->bag.at(goldStack) == 6);
    CHECK(guest->bag.at(plain) == 1);
    CHECK(guest->bag.at(stolen) == 0);
}

TEST_CASE("A fine cannot charge a player who arrives after the guard has been paid",
          "[crime][req:features/crime:R2][req:party/party-payment:R1]")
{
    CrimeGames games({{goldStack, 6}}, {{goldStack, 6}});
    games.home.law.input->Paid({6, {}});
    games.home.law.input->Confiscate({{}, {}, evidenceChest});
    games.Join({{goldStack, 6}, {Stolen(), 1}});
    CHECK(games.bags.CountItem(ana, kGold) == 3);
    CHECK(games.bags.CountItem(ben, kGold) == 3);
    CHECK(games.bags.CountItem(cy, kGold) == 6);
    CHECK(games.other.items.CountStack(Stolen()) == 1);
    CHECK(games.home.holders.objects.at(evidenceChest.form).items.empty());
}

TEST_CASE("A guest stealing a host drop names the loaded keeper with the item's owner even a cell away",
          "[crime][loose][drops][req:features/crime:R1][req:general/once:R1]")
{
    const auto keeperCell = GENERATE(0x31d2eu, 0x31d2fu);
    constexpr DropSite site{0x31d2e, 0, {10, 15, 20}};
    constexpr NativeDrop original{0xff002f15, 0x110421};
    constexpr uint32_t keeper = 0x13486;
    const Quantity dagger{Stolen(ItemId{0x13479}), 1};
    CrimeGames games({}, {{dagger.item, 1}});
    auto& home = games.home;
    auto& guest = games.guest;
    home.items.bag.erase(dagger.item);
    home.items.loose[original] = {dagger, site};
    REQUIRE(home.items.dropNames.Capture(original));
    games.host.Items().Dropped(original);
    games.Frame();
    REQUIRE(guest.items.twins.size() == 1);
    const auto [id, twin] = *guest.items.twins.begin();
    REQUIRE(twin.form != original.form);
    REQUIRE(home.items.twins.at(id) == original);
    REQUIRE(guest.items.stacks.at(id) == dagger);
    home.law.cell = site.cell;
    home.law.drops[id] = {{original.form, dagger.item.owner}, keeper, keeperCell};
    guest.items.forbidden.insert(id);
    REQUIRE(guest.game.Items().PickUp(id));
    games.Frame();
    CHECK(guest.items.pickups == std::vector{dagger});
    CHECK(games.bags.CountStack(ana, dagger.item) == 0);
    CHECK(games.bags.CountStack(ben, dagger.item) == 1);
    REQUIRE(home.law.thefts.size() == 1);
    CHECK(home.law.thefts.front().object == id);
    CHECK(home.law.thefts.front().player == second);
    CHECK(home.law.targets == std::vector<TheftTarget>{{keeper, dagger.item.owner}});
}

TEST_CASE("A warning gives only the thief's unbound lists to the owner even while its copy loads",
          "[crime][theft-warning][req:features/crime:E5][req:party/the-partys:R4][req:general/once:R4]")
{
    const auto bottle = Stolen();
    const auto elsewhere = Stolen(ItemId{0x13477});
    auto protectedList = bottle;
    protectedList.quest = true;
    protectedList.alias = SubjectId{0x123400000001};
    CrimeGames games({{bottle, 1}, {elsewhere, 1}, {protectedList, 1}}, {{bottle, 1}, {protectedList, 1}});
    auto& home = games.home;
    auto& guest = games.guest;
    games.Join({{bottle, 3}, {protectedList, 1}});
    REQUIRE(games.bags.CountStack(ben, protectedList) == 1);
    REQUIRE(guest.items.CountStack(protectedList) == 1);
    constexpr uint32_t keeper = 0x13486;
    guest.actors.unavailable.insert(keeper);
    home.actors.population = std::vector<NpcObservation>{{keeper, 87, Dressed({})}};
    home.holders.objects[keeper] = {87, shopOwner};
    guest.holders.objects[keeper] = {88, shopOwner};
    games.other.holders.objects[keeper] = {89, shopOwner};
    home.law.detection[second.actor] = 34;
    games.Take();
    REQUIRE(home.law.thefts.size() == 1);
    const auto thief = home.law.thefts.front().player;
    REQUIRE(thief == second);
    REQUIRE(games.bags.CountStack(ben, bottle) == 2);
    const auto owner = games.other.actors.actors.at(SubjectId{keeper}).key.body;
    const HolderTarget actor{{owner.actor, owner.life}, keeper, 87};
    home.law.Write({{}, 1});
    home.holders.reading = true;
    home.law.input->Confiscate({thief, shopOwner, actor});
    games.Frame();
    CHECK(games.bags.CountStack(ben, bottle) == 2);
    CHECK(home.holders.objects.at(keeper).items.empty());

    SECTION("An expired recipient cannot take the bottles")
    {
        const bool sameHandle = GENERATE(false, true);
        if (sameHandle)
        {
            home.actors.population->clear();
            games.Frame();
            REQUIRE_FALSE(games.other.actors.actors.contains(owner.actor));
        }
        else
            home.holders.objects.at(keeper).handle = 90;
        home.holders.reading = false;
        games.Frame();
        CHECK(home.law.failed == std::vector<Quantity>{{bottle, 2}});
        CHECK(games.bags.CountStack(ben, bottle) == 2);
        CHECK(home.holders.objects.at(keeper).items.empty());
    }
    SECTION("The host can settle before the thief's copy is ready")
    {
        home.holders.reading = false;
        games.Frame();
        const Bag returned{{bottle, 2}};
        CHECK(home.holders.objects.at(keeper).items == returned);
        CHECK(games.other.holders.objects.at(keeper).items == returned);
        REQUIRE_FALSE(guest.actors.actors.contains(owner.actor));
        CHECK(guest.holders.objects.at(keeper).items.empty());
        CHECK(guest.items.CountStack(bottle) == 0);
        CHECK(guest.items.CountStack(elsewhere) == 1);
        CHECK(guest.items.CountStack(protectedList) == 1);
        CHECK(games.bags.CountStack(ben, protectedList) == 1);
        CHECK(games.bags.CountStack(ana, bottle) == 1);
        CHECK(games.bags.CountStack(cy, bottle) == 3);
        guest.actors.unavailable.clear();
        games.Frame();
        REQUIRE(guest.actors.actors.contains(owner.actor));
        CHECK(guest.holders.objects.at(keeper).items == returned);
        CHECK(home.holders.writes == 1);
        CHECK(guest.holders.writes == 1);
        CHECK(guest.law.state == PartyCrime{{}, 1});
        CHECK(guest.law.lines.empty());
    }
}

TEST_CASE_METHOD(CrimeGames, "A returning thief gets the current holds and only that guest gets the lock decision",
                 "[crime][world][req:general/arriving-later:R1][req:features/crime:E6][req:party/the-partys:R6]")
{
    Join();
    host.Leave(ben);
    guests.erase(guests.begin());
    home.law.Write({{{0x28170, 55, 11, 14, 12, true}, {holdFaction, 0, 50, 50, 0}}, 2});
    Frame();

    CrimeGame back{PlayerId{54}, {SubjectId{0x400000002}, LifeId{2}}};
    back.law.Write({{{0x28170, 1, 2}}, 1});
    REQUIRE(host.Join(back.id, {back.body}, {}, static_cast<CharacterId>(second.actor)));
    guests.push_back(&back);
    back.game.Actors().Report(Dressed(back.body));
    Frame();
    CHECK(back.law.state == home.law.state);
    CHECK(other.law.state == home.law.state);
    CHECK(back.law.lines.empty());
    back.law.input->Alarm({.player = back.body, .lock = 0x1234, .opening = 81});
    Frame();
    CHECK(home.law.checks == std::vector{std::pair{back.body, 0x1234u}});
    CHECK(back.law.caught == std::vector<uint32_t>{81});
    CHECK(other.law.caught.empty());
    CHECK(home.law.caught.empty());
    back.law.Write({});
    Frame();
    CHECK(back.law.state == home.law.state);
    home.law.Write({});
    Frame();
    CHECK(back.law.state == PartyCrime{});
    CHECK(other.law.state == PartyCrime{});
}

TEST_CASE_METHOD(CrimeGames, "Only the host keeps sight of both guest copies between independent thefts and a fine",
                 "[crime][world][witness][req:features/crime:R1][req:features/crime:E1][req:party/the-partys:R6]"
                 "[req:party/party-payment:R1][req:party/party-payment:R2]")
{
    Join();
    home.holders.objects[strongbox.form].items[goldStack] = 74;
    guest.game.Holders().Use({strongbox});
    Frame(20);
    REQUIRE(home.law.sightings.size() == 2);
    CHECK(home.law.sightings.at(second.actor) >= 3);
    CHECK(home.law.sightings.at(third.actor) >= 3);
    CHECK(guest.law.sightings.empty());
    CHECK(other.law.sightings.empty());

    home.law.Write({{{holdFaction, 0, 0, 0, 0, true}}});
    Frame();
    CHECK(guest.law.state == home.law.state);
    CHECK(other.law.state == home.law.state);
    guest.law.Write({});
    Frame();
    CHECK(guest.law.state == home.law.state);
    home.law.Write({});
    Frame();
    CHECK(guest.law.state == PartyCrime{});
    CHECK(other.law.state == PartyCrime{});

    const auto steal = [&](int32_t level, size_t attempt) {
        home.law.detection[second.actor] = level;
        guest.game.Holders().Use({strongbox, HolderMove{HolderActions::Steal, {goldStack, 37}}});
        Frame();
        REQUIRE(home.law.thefts.size() == attempt);
        const auto& deed = home.law.thefts.back();
        CHECK(deed.player == second);
        CHECK(deed.object == SubjectId{strongbox.form});
        CHECK(deed.stack.item.owner == shopOwner);
        CHECK(deed.stack.count == 37);
        home.law.Respond();
        Frame();
    };
    steal(-18, 1);
    CHECK(home.law.state == PartyCrime{});
    CHECK(guest.law.state == PartyCrime{});
    home.law.reset.clear();
    steal(34, 2);
    CHECK(home.law.reset == std::set{second.actor, third.actor});
    CHECK(bags.CountStack(ben, goldStack) == 74);
    REQUIRE(home.law.state == PartyCrime{{{holdFaction, 0, 19}}});
    CHECK(guest.law.state == home.law.state);
    CHECK(other.law.state == home.law.state);

    home.menu.onSay = [&](const LineCause&) {
        REQUIRE(home.law.lines == std::vector<BountyLine>{{holdFaction, 19}});
        home.law.input->Paid({19, {guard}});
        home.law.Write({});
    };
    Arrest();
    guest.Pick();
    Frame();
    REQUIRE(home.menu.picks.size() == 1);
    // Rounding a 19-gold price down across three players leaves 18 for the only funded purse.
    CHECK(bags.CountStack(ben, goldStack) == 56);
    CHECK(guest.items.CountStack(goldStack) == 56);
    CHECK(other.law.state == PartyCrime{});
    CHECK(guest.law.lines == home.law.lines);
    CHECK(home.law.thefts.size() == 2);
}

TEST_CASE_METHOD(CrimeGames,
                 "A witnessed guest assault charges the violent bucket once and the guard can target the guest",
                 "[crime][witness][party-aggro][req:features/crime:R1][req:features/crime:E1][req:general/once:R1]")
{
    Join();
    guest.combat.input->Landed({second, guard, 18});
    Frame();
    REQUIRE(home.combat.hits == std::vector{Strike{second, guard, 18, 0, 1}});
    REQUIRE(home.combat.retaliated == std::vector{second});
    const auto& hit = home.combat.hits.front();
    // 38626 on the victim's game raised 37425. The alarm was also attempted by a guest's copy.
    guest.law.Assault(hit);
    CHECK_FALSE(guest.law.pending);
    home.law.detection[first.actor] = -18;
    home.law.detection[second.actor] = 20;
    home.law.Assault(hit);
    REQUIRE(home.law.pending);
    home.law.detection[second.actor] = -18;
    home.law.Respond(true);
    home.combat.local[guard.actor] = {guard, 1, 9, second, {second}};
    Frame();
    for (const auto* side : {&home, &guest, &other})
    {
        CHECK(side->law.state == PartyCrime{{{holdFaction, 40, 0}}});
        CHECK(side->law.lines == std::vector<BountyLine>{{holdFaction, 40}});
    }
    CHECK(guest.combat.copies.at(guard.actor).target == second);
    CHECK(other.combat.copies.at(guard.actor).target == second);
    CHECK(home.combat.enemies.at(guard.actor).hostile);
}

TEST_CASE("A guest pickup reaching the host before a guard choice is judged before that line spends gold",
          "[crime][witness][dialogue][req:general/once:R3][req:features/crime:R1]")
{
    CrimeGames games({{goldStack, 5}});
    auto& home = games.home;
    auto& guest = games.guest;
    home.law.Report(5);
    games.bags.Place({cup, Stolen(), true});
    for (auto* side : {&home, &guest})
    {
        side->items.objects[cup] = true;
        side->items.stacks[cup] = {Stolen(), 1};
    }
    games.Arrest();
    REQUIRE(home.law.sightings.at(second.actor) >= 3);
    home.law.detection[second.actor] = 34;
    home.menu.onSay = [&](const LineCause&) {
        REQUIRE(home.law.thefts.size() == 1);
        const auto seen =
            home.law.input->Pending(FakeJustice::keeperProcess, home.law.pending, FakeJustice::keeperHandle);
        REQUIRE(seen.decision == WitnessDecision::Seen);
        home.law.input->Paid({5, {guard}});
        home.law.Write({});
    };
    // Both requests are already in the same reliable batch when the host resumes.
    guest.items.forbidden.insert(cup);
    Tap(guest.game);
    guest.Pick();
    games.Frame();
    REQUIRE(home.menu.picks.size() == 1);
    CHECK(games.bags.CountStack(ben, goldStack) == 1); // Five gold among two players costs four.
    CHECK(guest.items.CountStack(goldStack) == 1);
    CHECK(games.bags.CountStack(ben, Stolen()) == 1);
    CHECK(guest.law.state == PartyCrime{});
}
