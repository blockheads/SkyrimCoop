#include <Messages/StoryCallMessages.h>
#include <fake/ActorGames.h>
#include <fake/FakeScripts.h>
#include <fake/FixtureGame.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("Only the subscribed camera can report changes for this world, viewer life and target", "[sight][questions]")
{
    FakeInventory inventory;
    FakeScripts scripts;
    FixtureGame host{world, ana, ana, first, {.inventory = inventory, .scripts = &scripts}};
    REQUIRE(host.Join(ana, {first}));
    REQUIRE(host.Join(ben, {second}));
    REQUIRE(host.Join(cy, {third}));
    host.UpdateAt(100);
    host.BetweenFrames();
    const auto vm = host.ScriptInput();
    const SightQuestion question{{{}, 0x709d4}, second};
    const auto ask = [&] { return vm->sight.Read(*vm->View(), question, false); };
    REQUIRE_FALSE(ask().has_value());
    host.UpdateAt(125);
    host.BetweenFrames();
    Session viewer(world, ben, ana);
    const auto nextCheck = [&] {
        for (auto& packet : host.Outgoing())
            if (packet.destination == ben)
                viewer.Bind(ana).Receive(std::move(packet.bytes));
        std::vector<SightCheck> checks;
        for (const auto& input : viewer.Drain())
            if (input.notice)
                if (const auto* request = MessageAs<NotifyCheckSight>(*input.notice))
                    checks.push_back(*request);
        REQUIRE(checks.size() == 1);
        return checks.front();
    };
    const auto check = nextCheck();
    REQUIRE(check.ticket != ActionId{});
    REQUIRE(check.viewer == second);
    const auto report = [&](PlayerId aSender, SightCheck aCheck, bool aSees = true, WorldId aWorld = world) {
        Session game(aWorld, aSender, ana);
        game.Send(MessageFrom<RequestReportSight>(SightReport{aCheck, true, aSees}));
        for (auto& packet : game.Outgoing())
            host.Bind(aSender).Receive(std::move(packet.bytes));
    };
    report(cy, check);
    report(ben, check, true, WorldId{71});
    report(ben, {check.ticket, {second.actor, LifeId{33}}, check.target});
    report(ben, {check.ticket, second, {{}, 0x300}});
    report(ben, {ActionId{}, second, check.target});
    host.UpdateAt(150);
    host.BetweenFrames();
    CHECK_FALSE(ask().has_value());
    report(ben, check);
    host.UpdateAt(175);
    host.BetweenFrames();
    CHECK(ask() == true);

    // A change uses the same ordered ticket. An idle interval sends no camera traffic.
    report(ben, check, false);
    host.UpdateAt(275);
    host.BetweenFrames();
    CHECK(ask() == false);
    host.UpdateAt(3000);
    host.BetweenFrames();
    CHECK(ask() == false);
    host.UpdateAt(3125);
    host.BetweenFrames();
    // A delayed answer survives a renewal of the same active watch.
    REQUIRE(nextCheck() == check);
    report(ben, check);
    host.UpdateAt(3150);
    host.BetweenFrames();
    CHECK(ask() == true);

    // After idle expiry a new subscription cannot use a previous ticket.
    host.UpdateAt(7200);
    host.BetweenFrames();
    REQUIRE_FALSE(ask().has_value());
    host.UpdateAt(7225);
    host.BetweenFrames();
    const auto fresh = nextCheck();
    REQUIRE(fresh.ticket != check.ticket);
    report(ben, check);
    host.UpdateAt(7250);
    host.BetweenFrames();
    CHECK_FALSE(ask().has_value());
    report(ben, fresh);
    host.UpdateAt(7275);
    host.BetweenFrames();
    CHECK(ask() == true);
}
