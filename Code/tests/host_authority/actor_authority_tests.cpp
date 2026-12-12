#include <fake/ActorGames.h>
#include <limits>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("Only the host declares NPCs and each player reports just their admitted life",
          "[Characters][copies][req:general/same-on-every-game:R4]")
{
    ActorGames p;
    REQUIRE_FALSE(p.host.Join(cy, {first}));
    p.guest.Actors().Report(Dressed(first));
    p.guest.Actors().Report(Dressed(guard));
    p.guest.Actors().Report(Dressed({second.actor, LifeId{17}}));
    p.host.Actors().Report(Dressed(second));
    auto corrupt = Dressed(second);
    corrupt.state.alpha = std::numeric_limits<float>::quiet_NaN();
    p.guest.Actors().Report(corrupt);
    p.Settle();
    CHECK(p.home.actors.empty());
    CHECK(p.away.actors.empty());
    p.host.Actors().Report(Dressed(guard));
    p.guest.Actors().Report(Dressed(second));
    p.Settle();
    p.guest.Actors().RetireNpc(guard);
    p.host.Actors().RetireNpc(second);
    p.Settle();
    CHECK(p.away.actors.contains(guard.actor));
    CHECK(p.home.actors.contains(second.actor));
    const auto old = p.host.Bind(ben);
    p.guest.Actors().Report(Dressed(second));
    const auto input = p.guest.Outgoing();
    REQUIRE(input.size() == 1);
    old.Receive(input.front().bytes);
    p.host.Leave(ben);
    old.Receive(input.front().bytes);
    p.Settle();
    CHECK(p.home.actors.empty());
    CHECK_FALSE(p.host.Actors().Status()->actors.contains(second.actor));
}
