#include <Messages/StoryCallMessages.h>
#include <fake/ActorGames.h>
#include <fake/FakeScripts.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("Only the challenged camera can answer once for this world, viewer life and target", "[sight][questions]")
{
    FakeInventory inventory;
    FakeScripts scripts;
    Game host{world, ana, ana, first, {.inventory = inventory, .scripts = &scripts}};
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
    for (auto& packet : host.Outgoing())
        if (packet.destination == ben)
            viewer.Bind(ana).Receive(std::move(packet.bytes));
    SightCheck check;
    for (const auto& input : viewer.Drain())
        if (input.notice)
            if (const auto* request = MessageAs<NotifyCheckSight>(*input.notice))
                check = *request;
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
    report(ben, check, false);
    host.UpdateAt(175);
    host.BetweenFrames();
    CHECK(ask() == true);
}
