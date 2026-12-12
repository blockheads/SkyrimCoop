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
    CHECK(RequestActivation(0x109487, false, false));
    CHECK_FALSE(RequestActivation(0x109487, false, true));
    CHECK_FALSE(RequestActivation(0x109487, true, false));
    CHECK_FALSE(RequestActivation(0x111, false, false));
}
