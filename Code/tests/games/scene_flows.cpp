#include <Messages/SceneMessages.h>
#include <fake/FakeScenes.h>
#include <fake/Party.h>
#include <game/GameInput.h>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr uint32_t walk = 0x401, fight = 0x40;
constexpr WaitingStack waiting{321, 456};
const SceneSource quest{{world}, 99}, other{{world}, 100};
const SceneSource lever{{world, {.player = ben, .character = second}}, 500};
const ScreenEffect take{.op = ScreenOp::Controls, .flags = walk | fight};
const ScreenEffect give{.op = ScreenOp::Controls, .release = true, .flags = walk | fight};
const ScreenEffect notice{.op = ScreenOp::Notice, .text = "The ground shakes"};
const ScriptBox box{"Offer the sword?", {{"Yes"}, {" "}, {"No"}}};

struct SceneGames
{
    FakeInventory homeBag, awayBag;
    FakeScenes home, away;
    Game host{world, ana, ana, first, {.inventory = homeBag, .scenes = &home}};
    Game guest{world, ben, ana, second, {.inventory = awayBag, .scenes = &away}};
    std::shared_ptr<SceneCallbacks> vm = host.ScreenInput();

    SceneGames()
    {
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}));
        Frames();
    }
    void Submit(ScreenAnswer aAnswer)
    {
        Wire::Buffer bytes;
        Wire::Buffer::Writer writer(&bytes);
        Wire::Write(writer, world);
        MessageFrom<RequestScreenAnswer>(aAnswer).Serialize(writer);
        host.Bind(ben).Receive(bytes.ToString(writer.Size()));
    }
    void Frames(int aCount = 5)
    {
        while (aCount-- > 0)
        {
            for (auto& packet : guest.Outgoing())
                host.Bind(ben).Receive(std::move(packet.bytes));
            host.Update();
            for (auto& packet : host.Outgoing())
                guest.Bind(ana).Receive(std::move(packet.bytes));
            guest.Update();
            host.BetweenFrames();
            guest.BetweenFrames();
        }
    }
};
} // namespace

TEST_CASE_METHOD(SceneGames, "A story's notification shows on every game once. A deed stays with its player",
                 "[messages][screen][req:party/the-partys:R10][req:party/each-players-own:R8]")
{
    vm->Post(quest, notice);
    vm->Post(lever, {.op = ScreenOp::Notice, .text = "You lack a sword"});
    Frames();
    CHECK(home.played == std::vector{notice});
    REQUIRE(away.played.size() == 2);
    CHECK(away.played.front() == notice);
    CHECK(away.played.back().text == "You lack a sword");

    auto calls = host.ScriptInput();
    const auto stage = ScriptInvocation{calls->View(), lever.cause}.Plan({{"Quest", "SetStage"}});
    calls->Registered(55, {UpdateEvent::RealTime, Registration::Once}, stage.cause);
    const auto tick = calls->Event({55, "OnUpdate"}, {});
    REQUIRE(tick);
    vm->Post({*tick, 55}, notice);
    Frames();
    CHECK(home.played.size() == 2);
    CHECK(away.played.size() == 3);
}

TEST_CASE_METHOD(SceneGames, "A story box waits for the host even in death, then closes everywhere", "[messages][req:party/who-the-player-is:R7]")
{
    host.SetPlayer(ana, {first, false});
    REQUIRE(vm->Ask(quest, waiting, box));
    Frames();
    REQUIRE(home.shown.size() == 1);
    REQUIRE(away.shown == home.shown);
    const auto id = home.shown.front().id;
    away.answer = ScreenAnswer{id, 0};
    Frames();
    CHECK(home.resumed.empty());
    CHECK(home.closed.empty());
    home.answer = ScreenAnswer{id, 2};
    Frames();
    CHECK(away.closed == std::vector{id});
    REQUIRE(home.resumed.size() == 1);
    CHECK(home.resumed.front() == std::pair{waiting, 2});
    CHECK(away.resumed.empty());
    REQUIRE_FALSE(away.played.empty());
    CHECK(away.played.back().text == "No");
}

TEST_CASE_METHOD(SceneGames, "A guest's action's box follows the picker. Only the offered buttons can resume the VM",
                 "[messages][scripts][req:party/who-the-player-is:R7]")
{
    REQUIRE(vm->Ask(lever, waiting, box));
    Frames();
    REQUIRE(away.shown.size() == 1);
    CHECK(home.shown.empty());
    const auto id = away.shown.front().id;
    Submit({id, 1});
    Submit({id, 30});
    Frames();
    CHECK(home.resumed.empty());
    SECTION("One answer through the native callback and a stale repeat")
    {
        away.answer = ScreenAnswer{id, 0};
        Frames();
        Submit({id, 2});
        Frames();
        REQUIRE(home.resumed.size() == 1);
        CHECK(home.resumed.front() == std::pair{waiting, 0});
    }
    SECTION("Disconnect settles the waiting stack without picking a button")
    {
        host.Leave(ben);
        Frames();
        REQUIRE(home.resumed.size() == 1);
        CHECK(home.resumed.front() == std::pair{waiting, -1});
    }
}

TEST_CASE_METHOD(SceneGames, "A box refused by Skyrim never leaves a stack waiting", "[messages][req:party/who-the-player-is:R7]")
{
    away.refuse = true;
    REQUIRE(vm->Ask(lever, waiting, box));
    Frames();
    REQUIRE(home.resumed.size() == 1);
    CHECK(home.resumed.front() == std::pair{waiting, -1});
    CHECK(away.shown.size() == 1);
}

TEST_CASE_METHOD(SceneGames, "Two cutscenes and a player's own moment each give back only what they took",
                 "[cutscene][screen][req:party/the-partys:R10]")
{
    const auto privateMoment = SceneSource{{world, lever.cause.line, -1, true}, 99};
    home.view.enabled &= ~fight;
    vm->Post(quest, take);
    vm->Post(other, {.op = ScreenOp::Controls, .flags = walk});
    guest.ScreenInput()->Post(privateMoment, take);
    Frames();
    CHECK_FALSE(home.view.enabled & walk);
    CHECK_FALSE(away.view.enabled & fight);
    vm->Post(quest, give);
    Frames();
    CHECK_FALSE(home.view.enabled & (walk | fight));
    CHECK_FALSE(away.view.enabled & (walk | fight));
    vm->Post(other, give);
    Frames();
    CHECK(home.view.enabled == (UINT32_MAX & ~fight));
    CHECK_FALSE(away.view.enabled & (walk | fight));
    guest.ScreenInput()->Post(privateMoment, give);
    Frames();
    CHECK(away.view.enabled == UINT32_MAX);
}

TEST_CASE_METHOD(SceneGames, "Disconnect unwinds only this screen and cancels its own box once", "[cutscene][messages][req:party/the-partys:R10][req:features/session:R4]")
{
    home.view.first = true;
    vm->Post(quest, take);
    vm->Post(quest, {.op = ScreenOp::Perspective});
    vm->Post(quest, {.op = ScreenOp::Fade, .flags = 1, .duration = 1.f});
    REQUIRE(vm->Ask(quest, waiting, box));
    Frames();
    REQUIRE_FALSE(home.view.first);
    CHECK(host.ReleaseWorld());
    CHECK(host.ReleaseWorld());
    CHECK(home.view.first);
    CHECK(home.view.enabled == UINT32_MAX);
    CHECK(home.resumed.size() == 1);
    CHECK(home.closed.size() == 1);
    CHECK_FALSE(away.view.enabled & walk);
    CHECK(guest.ReleaseWorld());
    CHECK(away.view.enabled == UINT32_MAX);
    CHECK_FALSE(vm->Ask(quest, waiting, box));
}

TEST_CASE("A joiner inherits held controls and the current fade without replaying the shake", "[cutscene][join][req:party/the-partys:R10][req:general/arriving-later:R3]")
{
    FakeInventory a, b;
    FakeScenes home, late;
    Game host{world, ana, ana, first, {.inventory = a, .scenes = &home}};
    Game guest{world, ben, ana, second, {.inventory = b, .scenes = &late}};
    REQUIRE(host.Join(ana, {first}));
    const auto send = [&] {
        host.Update();
        for (auto& packet : host.Outgoing())
            guest.Bind(ana).Receive(std::move(packet.bytes));
        guest.Update();
        host.BetweenFrames();
        guest.BetweenFrames();
    };
    host.ScreenInput()->Post(quest, take);
    host.ScreenInput()->Post(quest, {.op = ScreenOp::Shake, .strength = 0.3f, .duration = 1.f});
    host.ScreenInput()->Post(quest, {.op = ScreenOp::Fade, .flags = 1, .duration = 2.f});
    host.ScreenInput()->Post(quest, notice);
    send();
    send();
    REQUIRE(host.Join(ben, {second}));
    send();
    send();
    REQUIRE(late.played.size() == 2);
    CHECK(late.played[0] == take);
    CHECK(late.played[1].op == ScreenOp::Fade);
    CHECK(late.played[1].duration == 0.f);
    host.ScreenInput()->Post(quest, give);
    send();
    send();
    CHECK(late.view.enabled == UINT32_MAX);
}
