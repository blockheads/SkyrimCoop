#include <catch2/catch.hpp>
#include <stealth/rules/Detection.h>

using namespace Coop;

TEST_CASE("Detection keeps native player identity and adds only another player", "[stealth]")
{
    CHECK(DetectsAsPlayer(true, CombatSide::World));
    CHECK(DetectsAsPlayer(false, CombatSide::OtherPlayer));
    CHECK_FALSE(DetectsAsPlayer(false, CombatSide::NpcCopy));
    CHECK_FALSE(DetectsAsPlayer(false, CombatSide::Npc));
    CHECK_FALSE(DetectsAsPlayer(false, CombatSide::World));
}
