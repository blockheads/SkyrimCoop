#include <Messages/StoryCallMessages.h>
#include <fake/ActorGames.h>
#include <fake/FakeScripts.h>
#include <fake/FixtureGame.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("Only the owner gets a stat call and a duplicate order cannot increment twice",
          "[scripts][player-stats][req:party/each-players-own:R2][req:general/once:R1]")
{
    FakeInventory home, away;
    FakeScripts local, visitor;
    FixtureGame host(world, ana, ana, first, {.inventory = home, .scripts = &local});
    Game guest(world, ben, ana, second, {.inventory = away, .scripts = &visitor});
    REQUIRE(host.Join(ana, {first}));
    REQUIRE(host.Join(ben, {second}));
    REQUIRE(host.Join(cy, {third}));
    host.UpdateAt(10);
    host.BetweenFrames();
    static_cast<void>(host.Outgoing());
    const ScriptCause cause{world, {{}, {}, ben, second}};
    REQUIRE(host.ScriptInput()->WaitForStat({71, 19, 3}, cause, {StatKind::Increment, "Horses Owned", 2}) ==
            ScriptPost::Queued);
    host.UpdateAt(20);
    host.BetweenFrames();
    Session other(world, cy, ana);
    for (const auto& packet : host.Outgoing())
    {
        if (packet.destination == cy)
            other.Bind(ana).Receive(packet.bytes);
        if (packet.destination == ben)
        {
            guest.Bind(ana).Receive(packet.bytes);
            guest.Bind(ana).Receive(packet.bytes);
        }
    }
    for (const auto& input : other.Drain())
        if (input.notice)
            CHECK_FALSE(MessageAs<NotifyPlayerStat>(*input.notice));
    guest.UpdateAt(30);
    guest.BetweenFrames();
    REQUIRE(visitor.statCalls.size() == 1);
    CHECK(visitor.stats.at("Horses Owned") == 2);
    CHECK(local.statCalls.empty());
}
