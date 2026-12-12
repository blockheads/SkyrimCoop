#include <Messages/JusticeMessages.h>
#include <fake/FakeJustice.h>

using namespace Coop;
using namespace Coop::Tests;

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

TEST_CASE_METHOD(CrimeGames, "An empty authoritative crime snapshot clears private crime on a late join", "[crime]")
{
    other.law.state = {{{holdFaction, 22, 7, 42, 66, true}}, 2};
    Join();
    CHECK(other.law.state == PartyCrime{});
    home.law.state = {{{holdFaction, 10, 0, 8, 4, false}, {0xfe999023, 0, 0, 0, 0, true}}, 2};
    Frame();
    CHECK(guest.law.state == home.law.state);
    CHECK(other.law.state == home.law.state);
    CHECK(other.law.lines.empty());
}
