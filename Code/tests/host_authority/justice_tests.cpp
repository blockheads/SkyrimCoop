#include <bit>
#include <Messages/HolderMessages.h>
#include <Messages/JusticeMessages.h>
#include <fake/FakeJustice.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(CrimeGames, "A late witness completion cannot erase the next assignment",
                 "[crime][witness][req:features/crime:E2]")
{
    auto& law = *home.law.input;
    law.Assign(11, 81, 43, true, -1000, second);
    CHECK(law.Pending(11, 81, 43).awaiting == second);
    CHECK(law.Pending(11, 81, 44).awaiting == ActorLife{});
    law.Assign(12, 81, 55, true, 33);
    CHECK(law.Pending(11, 81, 43).decision == WitnessDecision::Drop);
    CHECK(law.Pending(12, 81, 55).decision == WitnessDecision::Seen);
    law.Assign(11, 82, 43, true, 10);
    law.Resolved(11, 81);
    CHECK(law.Pending(11, 82, 43).awaiting == ActorLife{});
    CHECK(law.Pending(11, 81, 43).decision == WitnessDecision::Native);
    CHECK(law.Pending(11, 82, 45).decision == WitnessDecision::Drop);
    CHECK(law.Pending(11, 82, 43).decision == WitnessDecision::Seen);
    law.Assign(11, 0, 0, false, 0);
    CHECK(law.Pending(11, 82, 43).decision == WitnessDecision::Native);
    law.Resolved(12, 81);
    CHECK(law.Pending(12, 81, 55).decision == WitnessDecision::Native);
}

TEST_CASE_METHOD(CrimeGames, "Only an authenticated current player can name a caught pickpocket's NPC",
                 "[crime][req:features/crime:R1]")
{
    const auto submit = [&](Offence aAlarm, WorldId aWorld = world) {
        Session sender(aWorld, ben, ana);
        sender.Send(MessageFrom<RequestOffence>(aAlarm));
        for (auto& packet : sender.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
    };
    submit({second, 0, guard});
    submit({second, 2});
    submit({second, 3, {}, 1234});
    submit({second, 4, guard, 0, 1});
    submit({first, 5, guard});
    submit({{second.actor, LifeId{4}}, 6, guard});
    submit({second, 7, first});
    submit({second, 8, {guard.actor, LifeId{19}}});
    submit({second, 9, guard, 78, 1});
    submit({second, 10, guard}, WorldId{777});
    submit({second, 11, {}, 0xff000042, 1});
    home.law.input->Alarm({.player = first, .victim = guard}); // No guest request for a host-native alarm.
    Frame();
    CHECK(home.law.pockets.empty());
    CHECK(home.law.checks.empty());
    submit({second, 1, guard});
    submit({second, 1, guard});
    Frame();
    REQUIRE(home.law.pockets.size() == 1);
    CHECK(home.law.pockets.front() == std::pair{second, guard});
}

TEST_CASE_METHOD(CrimeGames, "Crime writers wake one read, including an enemy flag without a bounty",
                 "[crime][req:party/the-partys:R6]")
{
    const auto hostReads = home.law.reads;
    const auto guestReads = guest.law.reads;
    Frame(45);
    CHECK(home.law.reads == hostReads);
    CHECK(guest.law.reads == guestReads);
    home.law.Write({{{holdFaction, 0, 0, 0, 0, true}}, 1});
    home.law.input->Changed();
    Frame();
    CHECK(home.law.reads == hostReads + 1);
    CHECK(guest.law.reads == guestReads + 1);
    CHECK(guest.law.state == home.law.state);
    home.law.Write({{}, 1}); // 24504's cooldown expired.
    Frame();
    CHECK(guest.law.state == PartyCrime{{}, 1});
    guest.law.Write({{{holdFaction, 0, 30}}, 0});
    Frame();
    CHECK(guest.law.state == home.law.state);
    CHECK(home.law.reads == hostReads + 2);
}

TEST_CASE_METHOD(CrimeGames, "An empty authoritative crime snapshot clears private crime on a late join",
                 "[crime][req:general/arriving-later:R1]")
{
    other.law.Write({{{holdFaction, 22, 7, 42, 66, true}}, 2});
    Join();
    CHECK(other.law.state == PartyCrime{});
    home.law.Write({{{holdFaction, 10, 0, 8, 4, false}, {0xfe999023, 0, 0, 0, 0, true}}, 2});
    Frame();
    CHECK(guest.law.state == home.law.state);
    CHECK(other.law.state == home.law.state);
    CHECK(other.law.lines.empty());
}

TEST_CASE("Only an unprocessed inventory consequence holds a save", "[crime][save][req:features/crime:R2]")
{
    CrimeInput input;
    input.Report({holdFaction, 12});
    CHECK_FALSE(input.BagChangesPending());

    input.Confiscate({{}, {}, evidenceChest});
    input.Paid({12, {guard}});
    CHECK(input.BagChangesPending());
    REQUIRE(input.fines.Drain().size() == 1);
    CHECK(input.BagChangesPending());
    REQUIRE(input.confiscations.Drain().size() == 1);
    CHECK_FALSE(input.BagChangesPending());
}

TEST_CASE_METHOD(CrimeGames, "A broken pick retries only the same lock until that opening is caught",
                 "[crime][req:features/crime:E6][req:general/once:R3]")
{
    home.law.catchOn = 2;
    const auto send = [&](uint64_t sequence, uint32_t lock, uint32_t opening) {
        Session sender(world, ben, ana);
        sender.Send(MessageFrom<RequestOffence>({second, sequence, {}, lock, opening}));
        for (auto& packet : sender.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
    };
    send(1, 44, 7);
    send(1, 44, 7);
    send(2, 45, 7);
    send(3, 44, 6);
    Frame();
    REQUIRE(home.law.checks == std::vector{std::pair{second, 44u}});
    CHECK(guest.law.caught.empty());

    send(4, 44, 7);
    send(5, 44, 7);
    Frame();
    CHECK(home.law.checks.size() == 2);
    CHECK(guest.law.caught == std::vector<uint32_t>{7});
    send(6, 45, 8);
    Frame();
    CHECK(home.law.checks.back() == std::pair{second, 45u});
    CHECK(guest.law.caught == std::vector<uint32_t>{7, 8});
}

TEST_CASE_METHOD(CrimeGames, "Only an exact host withdrawal can price a theft regardless of the guest count",
                 "[crime][container-transfer][req:features/crime:R1][req:general/once:R4]")
{
    auto item = Stolen(ItemId{0x13479});
    item.health = 1.15f;
    item.name = "Keeper's lot";
    home.holders.objects.at(strongbox.form).items[item] = 7;
    guest.game.Holders().Use({strongbox});
    Frame();
    const auto request = [&](uint64_t press, const Quantity& amount, HolderAction action = HolderActions::Steal) {
        Session sender(world, ben, ana);
        const HolderRequest order{second, {SubjectId{strongbox.form}}, press, HolderMove{action, amount}};
        sender.Send(MessageFrom<RequestHolder>(order));
        for (auto& packet : sender.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
    };
    auto forged = item;
    forged.owner = shopOwner;
    request(2, {item, 0});
    request(3, {item, -1});
    request(4, {item, INT32_MIN});
    request(5, {forged, 7});
    request(6, {item, 1}, {false, std::bit_cast<HolderReason>(uint8_t{3})}); // No removal reason is assigned to 3.
    Frame();
    CHECK(home.law.thefts.empty());
    CHECK(home.holders.writes == 0);

    // The wire carries one list per press. Only the observed removal supplies a native quantity.
    const auto count = GENERATE(7, 0x8000, 0x10001, INT32_MAX);
    request(7, {item, count});
    request(7, {item, count});
    Frame();
    REQUIRE(home.law.thefts.size() == 1);
    CHECK(home.law.thefts.front().stack == Quantity{item, 7});
    CHECK(home.holders.writes == 1);
    CHECK(guest.items.CountStack(item) == 7);
    CHECK(bags.CountStack(ben, item) == 7);
}

TEST_CASE_METHOD(CrimeGames, "Identical bounty lines each play once and a late guest sees only the current debt",
                 "[crime][req:party/the-partys:R6][req:general/arriving-later:R3]")
{
    const BountyLine line{holdFaction, 5};
    home.law.Report(5);
    Frame();
    Join();
    REQUIRE(guest.law.lines == std::vector{line});
    CHECK(other.law.state == PartyCrime{{{holdFaction, 0, 5}}});
    CHECK(other.law.lines.empty());

    // Two alarms before the host reads the changed hold still produce two notices.
    home.law.Report(5);
    home.law.Report(5, true);
    Frame();
    CHECK(home.law.lines == std::vector<BountyLine>(3, line));
    CHECK(guest.law.lines == home.law.lines);
    CHECK(other.law.lines == std::vector<BountyLine>(2, line));
    CHECK(guest.law.state == PartyCrime{{{holdFaction, 5, 10}}});
    CHECK(other.law.state == guest.law.state);
}
