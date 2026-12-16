#include <catch2/catch.hpp>
#include <tools/rules/Spawning.h>

using namespace Coop;

TEST_CASE("Only an eligible candidate with configured odds needs a draw", "[tools]")
{
    const KillMoveFacts eligible{.allowed = true};
    CHECK(Dev::BeforeAttackRoll(true, {}, {}) == true);
    CHECK(Dev::BeforeAttackRoll(false, {}, eligible) == false);
    CHECK(Dev::BeforeAttackRoll(true, 60, {}) == false);
    CHECK(Dev::BeforeAttackRoll(true, 60, KillMoveFacts{}) == false);
    CHECK_FALSE(Dev::BeforeAttackRoll(false, 0, eligible).has_value());
    CHECK_FALSE(Dev::BeforeAttackRoll(true, 100, eligible).has_value());
}
