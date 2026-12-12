#include <Messages/DeathMessages.h>
#include <fake/DeathGames.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(DeathGames, "A fall cannot borrow a player, claim an old world or end the next life",
                 "[death][req:general/once:R3]")
{
    const auto report = MessageFrom<RequestPlayerFall>({second, first});
    Send(cy, report);
    Send(ben, report, WorldId{12});
    Send(ben, MessageFrom<RequestPlayerFall>({{second.actor, LifeId{99}}, first}));
    Frames(5);
    REQUIRE(host.PlayingCharacter(ben)->alive);
    away.death.Die();
    Frames(3);
    Send(ben, report);
    Frames(4);
    CHECK(host.Tools().DrainChat().size() == 1);
    now += 11000;
    Frames(20);
    REQUIRE(host.PlayingCharacter(ben)->body != second);
    Send(ben, report);
    Frames(4);
    CHECK(host.PlayingCharacter(ben)->alive);
    CHECK(host.Tools().DrainChat().empty());
}
