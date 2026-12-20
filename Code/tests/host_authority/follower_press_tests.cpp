#include <catch2/catch.hpp>
#include <followers/rules/Orders.h>

using namespace Coop;

TEST_CASE("Only a current player's fresh press reaches a live host NPC", "[followers][actors]")
{
    const PlayerId host{1}, guest{2};
    ActorFacts player{{SubjectId{100}, LifeId{4}}, guest, true, true};
    ActorFacts npc{{SubjectId{900}, LifeId{3}}, host, false, true};
    const FollowerRequest request{guest, {player.body, npc.body, 42}};
    const auto allowed = [&] { return AcceptPress(request, 41, player, npc, host); };
    CHECK(allowed());
    CHECK_FALSE(AcceptPress(request, 42, player, npc, host));
    player.owner = host;
    CHECK_FALSE(allowed());
    player.owner = guest;
    player.alive = false;
    CHECK_FALSE(allowed());
    player.alive = true;
    npc.player = true;
    CHECK_FALSE(allowed());
    npc.player = false;
    npc.owner = guest;
    CHECK_FALSE(allowed());
    npc.owner = host;
    npc.body.life = LifeId{5};
    CHECK_FALSE(allowed());
}

TEST_CASE("A press reaches the host's scripts whether or not the NPC talks", "[followers][actors]")
{
    Companion npc{{0xff002222, 0x111, 42}};
    CHECK_FALSE(RequestActivation(npc));
    npc.active = true;
    CHECK(RequestActivation(npc));
    CHECK_FALSE(KeepsLocalPress(npc));
    npc.talks = true;
    CHECK(RequestActivation(npc));
    CHECK(KeepsLocalPress(npc));
    npc.talks = false;
    npc.teammate = true;
    CHECK(RequestActivation(npc));
    npc.teammate = false;
    npc.mount = true;
    CHECK_FALSE(RequestActivation(npc));
    npc.mount = false;
    npc.dead = true;
    CHECK_FALSE(RequestActivation(npc));
    npc.dead = false;
    npc.combat = true;
    CHECK_FALSE(RequestActivation(npc));
}
