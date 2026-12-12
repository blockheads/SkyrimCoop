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

TEST_CASE_METHOD(CrimeGames, "Only an authenticated current player can name a caught pickpocket's NPC", "[crime]")
{
    const auto submit = [&](Offence aAlarm, WorldId aWorld = world) {
        Session sender(aWorld, ben, ana);
        sender.Send(MessageFrom<RequestOffence>(aAlarm));
        for (auto& packet : sender.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
    };
    submit({first, 5, guard});
    submit({{second.actor, LifeId{4}}, 6, guard});
    submit({second, 7, first});
    submit({second, 8, {guard.actor, LifeId{19}}});
    submit({second, 9, guard, 78, 1});
    submit({second, 10, guard}, WorldId{777});
    submit({second, 11, {}, 0xff000042, 1});
    Frame();
    CHECK(home.law.pockets.empty());
    CHECK(home.law.checks.empty());
    submit({second, 1, guard});
    submit({second, 1, guard});
    Frame();
    REQUIRE(home.law.pockets.size() == 1);
    CHECK(home.law.pockets.front() == std::pair{second, guard});
}

TEST_CASE_METHOD(CrimeGames, "Crime writers wake one read, including an enemy flag without a bounty", "[crime]")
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

TEST_CASE_METHOD(CrimeGames, "An empty authoritative crime snapshot clears private crime on a late join", "[crime]")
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

TEST_CASE("Only an unprocessed inventory consequence holds a save", "[crime][save]")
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
