#include <Messages/DeathMessages.h>
#include <Messages/FightMessages.h>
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

TEST_CASE_METHOD(DeathGames, "A combat exit from the previous life cannot start the party's recovery",
                 "[death][combat][req:features/respawn:R1]")
{
    const ActorLife returned{second.actor, LifeId{2}};
    host.SetPlayer(ben, {returned});
    home.death.Die();
    Send(ben, MessageFrom<RequestFight>({returned, 1}));
    Frames(6);
    REQUIRE(host.Life().Screen().stage == RecoveryStage::Fighting);

    Send(ben, MessageFrom<RequestFight>({second}));
    Send(cy, MessageFrom<RequestFight>({returned}));
    Frames(4);
    now += 15000;
    Frames(4);
    CHECK(host.Life().Screen().stage == RecoveryStage::Fighting);
    CHECK(home.death.revives == 0);

    Send(ben, MessageFrom<RequestFight>({returned}));
    Frames(4);
    CHECK(host.Life().Screen().seconds == 10);
}
