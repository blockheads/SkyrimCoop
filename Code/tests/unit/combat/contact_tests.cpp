#include <catch2/catch.hpp>
#include <combat/CombatTypes.h>

using namespace Coop;

TEST_CASE("Only the first matching physical contact is relayed", "[combat]")
{
    ContactSample event{true, true, 0xfeffffff, 0, 0xff};
    CHECK(event.Evidence(HitRoute::Relay, false) == WeaponContact{0xfeffffff, 15});
    CHECK_FALSE(event.Evidence(HitRoute::Relay, true));
    CHECK_FALSE(event.Evidence(HitRoute::Native, false));
    CHECK_FALSE(event.Evidence(HitRoute::Ignore, false));
    event.projectile = 1;
    CHECK_FALSE(event.Evidence(HitRoute::Relay, false));
    event.projectile = 0;
    event.source = 0xff000000;
    CHECK(event.Evidence(HitRoute::Relay, false) == WeaponContact{0, 15});
    event.hitter = false;
    CHECK_FALSE(event.Evidence(HitRoute::Relay, false));
    event.hitter = true;
    event.victim = false;
    CHECK_FALSE(event.Evidence(HitRoute::Relay, false));
}
