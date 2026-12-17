#include <Messages/SceneMessages.h>
#include <algorithm>
#include <fake/ConversationGames.h>
#include <fake/FakeSave.h>
#include <fake/FakeScenes.h>
#include <fake/FixtureGame.h>
#include <fake/TransportGames.h>
#include <game/GameInput.h>
#include <join/rules/SaveRequests.h>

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
    FakeCopies replicas;
    FakeConversation courier, listener;
    FixtureGame host{world, ana, ana, first, {.inventory = homeBag, .dialogue = &courier, .scenes = &home}};
    Game guest{
        world, ben, ana, second, {.inventory = awayBag, .copies = &replicas, .dialogue = &listener, .scenes = &away}};
    std::shared_ptr<SceneCallbacks> vm = host.ScreenInput();
    Game* otherGuest{};

    SceneGames()
    {
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}));
        Frames();
    }
    template <class T> void Deliver(Game& aGame, PlayerId aSender, const T& aMessage)
    {
        Wire::Buffer bytes;
        Wire::Buffer::Writer writer(&bytes);
        Wire::Write(writer, world);
        aMessage.Serialize(writer);
        aGame.Bind(aSender).Receive(bytes.ToString(writer.Size()));
    }
    void Submit(ScreenAnswer aAnswer)
    {
        Deliver(host, ben, MessageFrom<RequestScreenAnswer>(aAnswer));
    }
    // Skyrim handles local calls directly. The intercepted sinks see formatted text and filtered rows.
    void Show(Game& aGame, FakeScenes& aLocal, const ScriptInvocation& aCall, bool aModal,
              const ScreenEffect& aLine = notice)
    {
        const SceneSource source{aCall.cause, 99};
        switch (source.Message(*aCall.view))
        {
        case MessageRoute::Local:
            if (aModal)
                REQUIRE(aLocal.Open({{}, aCall.view->local, box}));
            else
                REQUIRE(aLocal.Play(aLine, nullptr));
            break;
        case MessageRoute::Relay:
            if (aModal)
                REQUIRE(aGame.ScreenInput()->Ask(source, waiting, box));
            else
                REQUIRE(aGame.ScreenInput()->Post(source, aLine));
            break;
        case MessageRoute::Ignore:
            break;
        }
    }
    void Frames(int aCount = 5)
    {
        while (aCount-- > 0)
        {
            for (auto& packet : guest.Outgoing())
                host.Bind(ben).Receive(std::move(packet.bytes));
            host.UpdateAt(0);
            for (auto& packet : host.Outgoing())
                (otherGuest && packet.destination == cy ? *otherGuest : guest).Bind(ana).Receive(std::move(packet.bytes));
            if (otherGuest)
                otherGuest->UpdateAt(0);
            guest.UpdateAt(0);
            host.BetweenFrames();
            guest.BetweenFrames();
        }
    }
};
} // namespace

TEST_CASE_METHOD(SceneGames, "A story's notification shows on every game once. A deed stays with its player",
                 "[messages][screen][req:general/once:R2][req:party/each-players-own:R8]")
{
    static_cast<void>(host.Tools().DrainChat()); // The guest joined.
    REQUIRE(guest.Tools().DrainChat().empty());
    vm->Post(quest, notice);
    vm->Post(lever, {.op = ScreenOp::Notice, .text = "You lack a sword"});
    Frames();
    CHECK(home.played == std::vector{notice});
    REQUIRE(away.played.size() == 2);
    CHECK(away.played.front() == notice);
    CHECK(away.played.back().text == "You lack a sword");

    const auto calls = host.ScriptInput();
    const auto stage = ScriptInvocation{calls->View(), lever.cause}.Plan({{"Quest", "SetStage"}});
    calls->Registered(55, {UpdateEvent::RealTime, Registration::Once}, stage.cause);
    const auto tick = calls->Event({55, "OnUpdate"}, {});
    REQUIRE(tick);
    vm->Post({*tick, 55}, notice);
    Frames();
    CHECK(home.played.size() == 2);
    CHECK(away.played.size() == 3);
    CHECK(host.Tools().DrainChat().empty());
    CHECK(guest.Tools().DrainChat().empty());
}

TEST_CASE_METHOD(SceneGames, "A world listener shares sleep notices and keeps the guest's separate update",
                 "[scripts][party-rest][req:party/who-the-player-is:R1][req:party/the-partys:R10]")
{
    const auto scripts = host.ScriptInput();
    const auto listener = lever.owner;
    scripts->Registered(listener, NativeKind{"Form", "RegisterForSleep"}.timer, lever.cause);
    scripts->Registered(listener, NativeKind{"Form", "RegisterForSingleUpdate"}.timer, lever.cause);
    for (const auto* name : {"OnSleepStart", "onsleepstop"})
    {
        const auto event = scripts->Event({listener, name}, {});
        REQUIRE(event);
        REQUIRE(vm->Post({*event, listener}, notice));
        Frames();
    }
    CHECK(home.played == std::vector{notice, notice});
    CHECK(away.played == home.played);
    const auto update = scripts->Event({listener, "OnUpdate"}, {});
    REQUIRE(update);
    CHECK(update->line.character == second);
}

TEST_CASE_METHOD(SceneGames, "A startup query bypassing SendEvent and its later timer stay on the loading screen",
                 "[screen][scripts][messages][req:party/the-partys:R10][req:party/each-players-own:R8]")
{
    const auto scripts = host.ScriptInput();
    const auto event = GENERATE("oNiNiT", "onplayerloadgame", "OnGameReload");
    scripts->Query(11, {}, 99, {}, event);
    scripts->Start(11, 12);
    const auto startup = scripts->Native(12, 99);
    const SceneSource local{startup.cause, 99};
    CHECK(local.Message(*startup.view) == MessageRoute::Local);
    vm->Post(local, notice);
    scripts->Registered(99, {UpdateEvent::RealTime, Registration::Once}, startup.cause);
    scripts->End(12);
    const auto timer = scripts->Event({99, "OnUpdate"}, {});
    REQUIRE(timer);
    vm->Post({*timer, 99}, notice);
    Frames();
    CHECK(home.played == std::vector{notice, notice});
    CHECK(away.played.empty());
}

TEST_CASE_METHOD(SceneGames, "A body box and a startup box stay here before a shared story question",
                 "[messages][scripts][req:party/the-partys:R10][req:party/each-players-own:R9]")
{
    const auto calls = host.ScriptInput();
    SECTION("A script attached to the host player")
    {
        calls->Query(11, {}, 0xffff00000014, {}, "OnEffectStart");
    }
    SECTION("A direct startup query")
    {
        calls->Query(11, {}, 99, {}, "OnInit");
    }
    calls->Start(11, 12);
    Show(host, home, calls->Native(12, 99), true);
    calls->End(12);
    REQUIRE(home.shown.size() == 1);
    CHECK(home.shown.front().id == ActionId{});
    CHECK_FALSE(vm->WaitingFor());
    REQUIRE(vm->Post(quest, notice));
    Show(host, home, calls->Native(13, 99), true);
    Frames();
    CHECK(away.played == std::vector{notice});
    REQUIRE(home.shown.size() == 2);
    REQUIRE(away.shown.size() == 1);
    CHECK(away.shown.front() == home.shown.back());
    home.answer = ScreenAnswer{home.shown.back().id, 0};
    Frames();
    CHECK(away.closed == std::vector{home.shown.back().id});
    CHECK(home.resumed == std::vector{std::pair{waiting, 0}});
}

TEST_CASE_METHOD(SceneGames, "A guest keeps its own modal and HUD lines local while the host presents the story once",
                 "[messages][scripts][req:party/each-players-own:R8][req:party/the-partys:R10]")
{
    const auto calls = guest.ScriptInput();
    const ScreenEffect startup{.op = ScreenOp::Notice, .text = "Setting up"};
    const ScreenEffect hint{.op = ScreenOp::Notice, .text = "Hotkey assigned"};
    calls->Query(11, {}, 99, {}, "OnInit");
    calls->Start(11, 12);
    Show(guest, away, calls->Native(12, 99), false, startup);
    calls->End(12);
    calls->Query(21, {}, 99, {}, "ShowHint");
    calls->Start(21, 22);
    const auto call = calls->Native(22, 99);
    Show(guest, away, call, true);
    Frames();
    REQUIRE(away.shown.size() == 1);
    CHECK(away.shown.front().chooser == ben);
    CHECK(home.shown.empty());
    CHECK(home.played.empty());
    CHECK(away.played == std::vector{startup});
    Show(guest, away, call, false, hint);
    CHECK(away.played == std::vector{startup, hint}); // No round trip.
    calls->End(22);
    Frames();
    CHECK(home.played.empty());
    CHECK_FALSE(vm->WaitingFor());

    // A restored guest stack and an explicit story cause must not repeat a host presentation.
    CHECK_FALSE(calls->Event({99, "OnTriggerEnter"}, {}));
    Show(guest, away, calls->Native(23, 99), false);
    const auto story = host.ScriptInput();
    story->Query(23, {}, 99, {});
    story->Start(23, 24);
    const auto hostCall = story->Native(24, 99);
    const auto stage = hostCall.Plan({{"Quest", "SetStage"}});
    REQUIRE(stage.cause.story);
    calls->Query(31, stage.cause, 99, {});
    calls->Start(31, 32);
    Show(guest, away, calls->Native(32, 99), false);
    calls->End(32);
    Show(host, home, {hostCall.view, stage.cause}, false);
    story->End(24);
    Frames();
    CHECK(home.played == std::vector{notice});
    CHECK(away.played == std::vector{startup, hint, notice});
}

TEST_CASE_METHOD(SceneGames, "A personal notice and an equip stay private before the next story notice",
                 "[messages][scripts][req:party/each-players-own:R8][req:party/each-players-own:R9]")
{
    const auto calls = guest.ScriptInput();
    const auto event = calls->Event({0xffff00000014, "OnItemEquipped"}, {});
    REQUIRE(event);
    calls->Query(11, event, 99, {});
    calls->Start(11, 12);
    const auto action = calls->Native(12, 99);
    REQUIRE(action.cause.personal);
    Show(guest, away, action, false, {.op = ScreenOp::Notice, .text = "Mine"});
    calls->End(12);
    const auto equip = host.ScriptInput()->Native(23, 99).Plan({{"Actor", "EquipItem"}, 0x14, 0x12eb7});
    CHECK_FALSE(equip.suppress);
    CHECK_FALSE(equip.items);
    CHECK_FALSE(equip.open);
    Frames();
    CHECK(home.played.empty());
    REQUIRE(away.played.size() == 1);
    CHECK(away.played.front().text == "Mine");
    REQUIRE(vm->Post(quest, notice));
    Frames();
    CHECK(home.played == std::vector{notice});
    REQUIRE(away.played.size() == 2);
    CHECK(away.played.back() == notice);
}

TEST_CASE_METHOD(SceneGames, "Plugin callbacks stay native and unknown screen operations cannot invoke or resume a script",
                 "[messages][scripts][req:party/each-players-own:R9][req:general/once:R1]")
{
    constexpr uintptr_t begin = 0x140000000, end = 0x143000000;
    CHECK(NativeKind::InImage(begin, begin, end));
    CHECK_FALSE(NativeKind::InImage(end, begin, end));
    CHECK_FALSE(NativeKind::InImage(0, begin, end));
    // Outside Skyrim's image 104651 goes straight to the original, even for a familiar name.
    if (!NativeKind::InImage(0x7ff100000000, begin, end))
        REQUIRE(away.Play({.op = ScreenOp::Notice, .text = "local plugin"}, nullptr));
    REQUIRE(vm->Post(quest, notice));
    Frames();
    CHECK(home.played == std::vector{notice});
    REQUIRE(away.played.size() == 2);
    CHECK(away.played.front().text == "local plugin");
    const ScreenEffect plugin{.op = static_cast<ScreenOp>(0xff), .text = "FillBookListSKSE"};
    Deliver(guest, ana, MessageFrom<NotifyScreenChange>({.id = ActionId{7001}, .effect = plugin}));
    Submit({ActionId{7002}, 1});
    Frames();
    CHECK(away.played.size() == 2);
    CHECK_FALSE(vm->WaitingFor());
    CHECK_FALSE(guest.ScreenInput()->WaitingFor());
    CHECK(home.resumed.empty());
    CHECK(away.resumed.empty());
    REQUIRE(vm->Post(quest, {.op = ScreenOp::Notice, .text = "host after"}));
    REQUIRE(vm->Ask(lever, waiting, box));
    Frames();
    REQUIRE(away.shown.size() == 1);
    away.answer = ScreenAnswer{away.shown.front().id, 2};
    Frames();
    CHECK(home.resumed == std::vector{std::pair{waiting, 2}});
    REQUIRE(home.played.size() == 2);
    REQUIRE(away.played.size() == 3);
    CHECK(home.played[1].text == "host after");
    CHECK(std::ranges::equal(home.played, std::span(away.played).subspan(1)));
}

TEST_CASE_METHOD(SceneGames, "A save waits for the named chooser from the VM call through the answer",
                 "[messages][save][req:features/tools:R2][req:general/once:R4]")
{
    guest.Actors().Report(Dressed(second));
    Frames();
    REQUIRE(host.SavingRecords());
    REQUIRE(vm->Ask(lever, waiting, box));
    CHECK_FALSE(host.SavingRecords());
    REQUIRE(vm->WaitingFor() == ben);
    Frames();
    REQUIRE(vm->WaitingFor() == ben);
    CHECK_FALSE(host.SavePoint());
    const auto refusal =
        ExplainRefusal(SaveRequest::Save, SaveFailure::Question, false, host.Tools().Name(*vm->WaitingFor()));
    CHECK(refusal.notice == "Wait for Ria to answer the message box before saving.");
    REQUIRE(away.shown.size() == 1);
    away.answer = ScreenAnswer{away.shown.front().id, 2};
    Frames();
    CHECK_FALSE(vm->WaitingFor());
    CHECK(host.SavingRecords());
}

TEST_CASE_METHOD(SceneGames, "A story box waits for the host even in death, then closes everywhere",
                 "[messages][req:party/who-the-player-is:R7][req:party/which-player:R5][req:general/once:R1]")
{
    host.SetPlayer(ana, {first, false});
    REQUIRE(vm->Ask(quest, waiting, box));
    Frames();
    REQUIRE(home.shown.size() == 1);
    REQUIRE(away.shown == home.shown);
    CHECK(home.shown.front().box == box);
    CHECK(home.shown.front().chooser == ana);
    const auto id = home.shown.front().id;
    SECTION("The host answers first") {}
    SECTION("An earlier press on the viewer does not choose for the host")
    {
        away.answer = ScreenAnswer{id, 0};
        Frames();
        Submit({id, 0});
        Frames();
        CHECK(away.played.empty());
    }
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
    REQUIRE(vm->Post(quest, notice));
    Frames();
    CHECK(away.played.back() == notice);
    CHECK(home.resumed.size() == 1);
}

TEST_CASE_METHOD(SceneGames, "A busy viewer gets the first answer before opening the next story box",
                 "[messages][req:party/who-the-player-is:R7][req:general/once:R1]")
{
    const WaitingStack next{322, 457};
    away.refuse = true;
    REQUIRE(vm->Ask(quest, waiting, box));
    REQUIRE(vm->Ask(other, next, {"Take the key?", {{"Yes"}}}));
    Frames();
    REQUIRE(home.shown.size() == 1);
    REQUIRE(away.attempts > 0);
    const auto firstId = home.shown.front().id;
    home.answer = ScreenAnswer{firstId, 2};
    Frames();
    REQUIRE(home.resumed.size() == 1);
    CHECK(home.resumed.front() == std::pair{waiting, 2});
    REQUIRE(away.played.size() == 1);
    CHECK(away.played.front().text == "Offer the sword? No");
    CHECK(away.shown.empty());

    away.refuse = false;
    home.answer = ScreenAnswer{firstId, 0}; // Late callback from the previous box.
    Frames();
    REQUIRE(home.shown.size() == 2);
    REQUIRE(away.shown.size() == 1);
    CHECK(away.shown.front() == home.shown.back());
    CHECK(home.resumed.size() == 1);
    home.answer = ScreenAnswer{home.shown.back().id, 0};
    Frames();
    REQUIRE(home.resumed.size() == 2);
    CHECK(home.resumed.back() == std::pair{next, 0});
    CHECK_FALSE(vm->WaitingFor());
}

TEST_CASE_METHOD(SceneGames, "A forced greeting suspends an old story box and can ask its own question",
                 "[messages][dialogue][force-greet][req:features/dialogue:R8][req:party/who-the-player-is:R7]")
{
    host.Actors().Report(Dressed(guard));
    guest.Actors().Report(Dressed(second));
    REQUIRE(vm->Ask(quest, waiting, box));
    Frames();
    REQUIRE(home.shown.size() == 1);
    const auto original = home.shown.front();
    host.Conversations().Vote({DialogueAction::Force, first, guard, {}, 0, 0, 40});
    Frames();
    REQUIRE(courier.screen.open);
    CHECK(home.closed == std::vector{original.id});
    CHECK(away.closed == home.closed);
    CHECK(home.resumed.empty());
    CHECK_FALSE(host.SavingRecords());

    const WaitingStack greeting{322, 457};
    REQUIRE(vm->Ask(other, greeting, {"Take the letter?", {{"Yes"}}}));
    Frames();
    REQUIRE(home.shown.size() == 2);
    home.answer = ScreenAnswer{home.shown.back().id, 0};
    Frames();
    REQUIRE(home.resumed.size() == 1);
    CHECK(home.resumed.front() == std::pair{greeting, 0});
    CHECK(home.shown.size() == 2);

    courier.reading.active = false;
    Frames();
    REQUIRE(home.shown.size() == 3);
    CHECK(home.shown.back() == original);
    CHECK(away.shown == home.shown);
    home.answer = ScreenAnswer{original.id, kNoButton}; // Another menu disappeared outside a conversation.
    Frames();
    REQUIRE(home.shown.size() == 4);
    CHECK(home.shown.back() == original);
    CHECK(home.resumed.size() == 1);
    home.answer = ScreenAnswer{original.id, 2};
    Frames();
    REQUIRE(home.resumed.size() == 2);
    CHECK(home.resumed.back() == std::pair{waiting, 2});
    CHECK_FALSE(vm->WaitingFor());
}

TEST_CASE_METHOD(SceneGames, "A guest's action's box follows the picker. Only the offered buttons can resume the VM",
                 "[messages][scripts][req:party/who-the-player-is:R7][req:party/each-players-own:R8]")
{
    const auto calls = host.ScriptInput();
    calls->Query(11, lever.cause, 99, {});
    calls->Start(11, 12);
    Show(host, home, calls->Native(12, 99), true);
    REQUIRE(vm->Post(quest, notice));
    Frames();
    REQUIRE(away.shown.size() == 1);
    CHECK(away.shown.front().chooser == ben);
    CHECK(home.shown.empty());
    const auto own = guest.ScriptInput()->Native(31, 0xffff00000014);
    const ScreenEffect after{.op = ScreenOp::Notice, .text = "guest after"};
    Show(guest, away, own, false, after);
    Frames();
    CHECK(home.played == std::vector{notice});
    CHECK(away.played == std::vector{notice, after});
    const auto id = away.shown.front().id;
    Submit({id, 1});
    Submit({id, 30});
    Submit({id, kNoButton});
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

TEST_CASE_METHOD(SceneGames, "Only the world VM can withhold a box. A busy menu retries without choosing",
                 "[messages][req:party/who-the-player-is:R7][req:general/once:R1]")
{
    CHECK_FALSE(guest.ScreenInput()->Ask(lever, waiting, box));
    away.refuse = true;
    REQUIRE(vm->Ask(lever, waiting, box));
    Frames();
    CHECK(away.attempts > 0);
    CHECK(away.shown.empty());
    CHECK(home.resumed.empty());
    away.refuse = false;
    Frames();
    REQUIRE(away.shown.size() == 1);
    const auto id = away.shown.front().id;
    away.answer = ScreenAnswer{id, kNoButton}; // Skyrim dropped the menu before the callback.
    Frames();
    REQUIRE(away.shown.size() == 2);
    CHECK(away.shown.back().id == id);
    CHECK(home.resumed.empty());
    away.answer = ScreenAnswer{id, 2};
    Frames();
    REQUIRE(home.resumed.size() == 1);
    CHECK(home.resumed.front() == std::pair{waiting, 2});
}

TEST_CASE_METHOD(SceneGames, "Leaving a standing stone unanswered never accepts its blessing",
                 "[messages][req:party/who-the-player-is:R7][req:general/once:R4]")
{
    // MESG 00016869 in story-box-host-answers. Accept is 0 and Cancel is 1.
    const ScriptBox stone{"Accept the sign of the stone?", {{"Accept"}, {"Cancel"}}};
    REQUIRE(vm->Ask(lever, waiting, stone));
    const bool shown = GENERATE(false, true);
    if (shown)
    {
        Frames();
        REQUIRE(away.shown.size() == 1);
    }
    host.Leave(ben);
    Frames();
    REQUIRE(home.resumed.size() == 1);
    const int32_t result = home.resumed.front().second;
    CHECK(result == -1);
    CHECK_FALSE(result == 0); // An if Show() == 0 grant takes the same branch as Cancel.
}

TEST_CASE_METHOD(SceneGames, "The carriage line fades both screens while a lever fades only the puller's",
                 "[cutscene][screen][dialogue][req:party/the-partys:R10][req:party/each-players-own:R8]")
{
    const ScreenEffect dark{.op = ScreenOp::Fade, .strength = .25f, .duration = 2.f};
    const ScreenEffect clear{.op = ScreenOp::Fade, .release = true, .duration = 1.f};
    auto ride = lever.cause;
    ride.line.info = 0x2211;
    const auto calls = host.ScriptInput();
    calls->Query(1, ride, ride.line.info, {});
    calls->Start(1, 42);
    const auto trip = calls->Native(42, ride.line.info);
    vm->Post({trip.cause, ride.line.info}, dark);
    Frames();
    CHECK(home.played == std::vector{dark});
    CHECK(away.played == home.played);
    vm->Post({trip.cause, ride.line.info}, clear);
    vm->Post(lever, dark);
    Frames();
    CHECK(home.played == std::vector{dark, clear});
    CHECK(away.played == std::vector{dark, clear, dark});
}

TEST_CASE_METHOD(SceneGames, "The host plays its own two control holds through the same layers as a guest",
                 "[cutscene][screen][req:party/the-partys:R10][req:general/once:R1]")
{
    vm->Post(quest, take);
    vm->Post(other, {.op = ScreenOp::Controls, .flags = walk});
    CHECK(home.played.empty());
    Frames();
    CHECK(home.played == std::vector{take});
    vm->Post(quest, give);
    Frames();
    CHECK_FALSE(home.view.enabled & walk);
    CHECK(home.view.enabled & fight);
    CHECK(away.played == home.played);
    vm->Post(other, give);
    Frames();
    CHECK(home.view.enabled == UINT32_MAX);
    CHECK(away.view.enabled == home.view.enabled);
    CHECK(home.played.size() == 3);
    CHECK(home.played == away.played);
}

TEST_CASE_METHOD(SceneGames, "Repeated control holds release once, one part at a time",
                 "[cutscene][screen][req:party/the-partys:R10]")
{
    const ScreenEffect combat{.op = ScreenOp::Controls, .release = true, .flags = fight};
    const ScreenEffect movement{.op = ScreenOp::Controls, .release = true, .flags = walk};
    vm->Post(quest, take);
    vm->Post(quest, take);
    vm->Post(other, give);
    Frames();
    REQUIRE(home.played == std::vector{take});
    vm->Post(quest, combat);
    Frames();
    CHECK(home.view.enabled == (UINT32_MAX & ~walk));
    CHECK(away.view.enabled == home.view.enabled);
    vm->Post(quest, give);
    Frames();
    CHECK(home.view.enabled == UINT32_MAX);
    CHECK(away.view.enabled == UINT32_MAX);
    CHECK(home.played == std::vector{take, combat, movement});
    CHECK(away.played == home.played);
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

TEST_CASE_METHOD(SceneGames, "A cutscene gives back the perspective after its last camera hold",
                 "[cutscene][screen][req:party/the-partys:R10]")
{
    home.view.first = true;
    vm->Post(quest, take);
    vm->Post(quest, {.op = ScreenOp::Perspective});
    vm->Post(quest, {.op = ScreenOp::Driven});
    Frames();
    CHECK_FALSE(home.view.first);
    CHECK(home.view.driven);
    vm->Post(quest, give);
    Frames();
    CHECK_FALSE(home.view.first);
    vm->Post(quest, {.op = ScreenOp::Driven, .release = true});
    Frames();
    CHECK(home.view.first);
    CHECK_FALSE(away.view.first);
    CHECK_FALSE(home.view.driven);
    CHECK_FALSE(host.Screen()->Directing());
    CHECK_FALSE(guest.Screen()->Directing());
}

TEST_CASE_METHOD(SceneGames, "A camera waits for its actor and follows the replacement registration",
                 "[cutscene][screen][copies][req:party/the-partys:R10]")
{
    away.view.target = 41;
    vm->Post(quest, {.op = ScreenOp::Camera, .target = guard});
    Frames();
    CHECK(away.targets.empty());
    host.Actors().Report(Dressed(guard));
    Frames(12);
    const auto before = replicas.actors.at(guard.actor).key;
    REQUIRE_FALSE(away.targets.empty());
    CHECK(away.targets.back().copy == before);
    replicas.Rebuild(guard.actor);
    guest.Actors().Changed({before, before});
    Frames(12);
    const auto after = replicas.actors.at(guard.actor).key;
    REQUIRE(after.model != before.model);
    CHECK(away.targets.back().copy == after);
    SECTION("The scene returns the previous camera")
    {
        vm->Post(quest, {.op = ScreenOp::Camera, .release = true});
        Frames();
        CHECK(away.view.target == 41);
    }
    SECTION("Another view has already taken the camera")
    {
        away.view.target = 17;
        vm->Post(quest, {.op = ScreenOp::Camera, .release = true});
        Frames();
        CHECK(away.view.target == 17);
    }
    CHECK_FALSE(guest.Screen()->Directing());
}

TEST_CASE_METHOD(SceneGames, "Disconnect removes a shared music layer once even when two scenes held it",
                 "[screen][cutscene][req:party/the-partys:R10][req:general/once:R1]")
{
    const ScreenEffect music{.op = ScreenOp::Music, .form = 500};
    vm->Post(quest, music);
    vm->Post(other, music);
    Frames();
    CHECK(home.played == std::vector{music});
    REQUIRE(host.ReleaseWorld());
    REQUIRE(home.played.size() == 2);
    CHECK(home.played.back().release);
}

TEST_CASE_METHOD(TransportGames, "A host leaving an unanswered box still publishes the final party record",
                 "[messages][play][save][req:general/once:R4][req:features/session:R3]")
{
    Host();
    Step();
    const auto calls = host.Playing()->ScreenInput();
    REQUIRE(calls->Ask(quest, waiting, box));
    Until([&] { return !local.screen.shown.empty(); });
    const auto published = local.native.publications;
    local.play.Leave();
    Until([&] { return local.play.Idle(); });
    CHECK(local.play.Problem().empty());
    CHECK(local.native.publications > published);
    CHECK(local.screen.closed.size() == 1);
    REQUIRE(local.screen.resumed.size() == 1);
    CHECK(local.screen.resumed.front() == std::pair{waiting, -1});
    CHECK_FALSE(calls->WaitingFor());
}

TEST_CASE_METHOD(SceneGames, "The old screen detaches before a load and never writes the replacement",
                 "[cutscene][messages][load][req:party/the-partys:R10][req:general/once:R4]")
{
    GameInput input;
    input.PublishLife(host);
    vm->Post(quest, take);
    REQUIRE(vm->Ask(quest, waiting, box));
    Frames();
    REQUIRE_FALSE(home.view.enabled & walk);
    input.replaced = true;
    input.screen.exchange(nullptr)->Detach(&home);
    CHECK(home.view.enabled == UINT32_MAX);
    // A new game can have its own locks and a stack with the same number.
    home.view.enabled &= ~walk;
    host.AbandonWorld();
    REQUIRE(host.ReleaseWorld());
    CHECK_FALSE(home.view.enabled & walk);
    CHECK(home.resumed.empty());
    CHECK_FALSE(vm->Ask(quest, waiting, box));
}

TEST_CASE_METHOD(SceneGames, "Disconnect unwinds only this screen and cancels its own box once",
                 "[cutscene][messages][req:general/once:R4][req:party/the-partys:R10]")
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

TEST_CASE("A joiner inherits held controls and the current fade without replaying the shake",
          "[cutscene][join][req:general/arriving-later:R1][req:general/arriving-later:R3]")
{
    FakeInventory a, b;
    FakeScenes home, late;
    FixtureGame host{world, ana, ana, first, {.inventory = a, .scenes = &home}};
    Game guest{world, ben, ana, second, {.inventory = b, .scenes = &late}};
    REQUIRE(host.Join(ana, {first}));
    const auto send = [&] {
        host.UpdateAt(0);
        for (auto& packet : host.Outgoing())
            guest.Bind(ana).Receive(std::move(packet.bytes));
        guest.UpdateAt(0);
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

TEST_CASE_METHOD(SceneGames, "A late guest sees the remaining dragon absorb and the held fade",
                 "[screen][join][dragonborn][req:general/arriving-later:R2][req:general/arriving-later:R3]")
{
    const ScreenEffect absorb{.op = ScreenOp::Image, .form = 0x280be, .strength = 1.f};
    const ScreenEffect dark{.op = ScreenOp::Image, .form = 0xf756e, .strength = 1.f};
    REQUIRE(vm->Post(quest, absorb));
    REQUIRE(vm->Post(quest, dark));
    Frames();
    REQUIRE(home.images.size() == 2);
    REQUIRE(away.images.size() == 2);
    enum class AtJoin : uint8_t
    {
        Finished,
        Playing,
        Restored
    };
    const auto state = GENERATE(AtJoin::Finished, AtJoin::Playing, AtJoin::Restored);
    const bool running = state != AtJoin::Finished;
    if (running)
        home.images.at(absorb.form) = {.elapsed = 1.75f, .duration = 18.f};
    else
    {
        home.images.erase(absorb.form);
        away.images.erase(absorb.form);
    }
    Frames();

    FakeInventory bag;
    FakeScenes late;
    const bool restored = state == AtJoin::Restored;
    if (restored)
        late.images[absorb.form] = {.elapsed = .25f, .duration = 18.f};
    Game arrival{world, cy, ana, third, {.inventory = bag, .scenes = &late}};
    otherGuest = &arrival;
    REQUIRE(host.Join(cy, {third}));
    Frames();
    arrival.BetweenFrames();
    CHECK(home.played == std::vector{absorb, dark});
    CHECK(away.played == home.played);
    auto held = dark;
    held.resume = 0;
    if (running)
    {
        auto partial = absorb;
        partial.resume = 1.75f;
        CHECK(late.played == std::vector{partial, held});
        CHECK(late.images.at(absorb.form).elapsed == 1.75f);
        CHECK(late.imageStarts == (restored ? 1 : 2));
        return;
    }
    CHECK(late.played == std::vector{held});

    REQUIRE(vm->Post(other, absorb));
    Frames();
    arrival.BetweenFrames();
    CHECK(home.played == std::vector{absorb, dark, absorb});
    CHECK(away.played == home.played);
    CHECK(late.played == std::vector{held, absorb});
}

TEST_CASE_METHOD(SceneGames, "A held fade restored by Skyrim has one instance and the story can still remove it",
                 "[screen][join][save-sync][req:general/once:R2][req:party/the-partys:R10]")
{
    const ScreenEffect dark{.op = ScreenOp::Image, .form = 0xf756e, .strength = 1.f};
    const bool loadedWorld = GENERATE(true, false);
    if (loadedWorld)
    {
        // Both games loaded a save written with the fade already on screen.
        home.images[dark.form] = {};
        away.images[dark.form] = {};
    }
    else
    {
        REQUIRE(vm->Post(quest, dark));
        Frames();
    }

    FakeInventory bag;
    FakeScenes late;
    late.images[dark.form] = {}; // 35657 restored the instance from the transferred world.
    Game arrival{world, cy, ana, third, {.inventory = bag, .scenes = &late}};
    otherGuest = &arrival;
    REQUIRE(host.Join(cy, {third}));
    Frames();
    arrival.BetweenFrames();
    CHECK(late.imageStarts == 0);
    CHECK(late.images.contains(dark.form));

    auto stop = dark;
    stop.release = true;
    REQUIRE(vm->Post(quest, stop));
    Frames();
    arrival.BetweenFrames();
    CHECK(home.images.empty());
    CHECK(away.images.empty());
    CHECK(late.images.empty());
}

TEST_CASE_METHOD(SceneGames, "A join in the frame of Apply inherits the image before the host can play it",
                 "[screen][join][req:general/arriving-later:R5]")
{
    const ScreenEffect dark{.op = ScreenOp::Image, .form = 0xf756e, .strength = 1.f};
    REQUIRE(vm->Post(quest, dark));
    host.UpdateAt(0);
    REQUIRE(home.images.empty());

    FakeInventory bag;
    FakeScenes late;
    Game arrival{world, cy, ana, third, {.inventory = bag, .scenes = &late}};
    otherGuest = &arrival;
    REQUIRE(host.Join(cy, {third}));
    host.BetweenFrames();
    Frames();
    arrival.BetweenFrames();
    CHECK(late.played == std::vector{dark});
    CHECK(away.played == late.played);
    CHECK(home.played == late.played);
}

TEST_CASE("Only continuing party fades survive entry from the host save",
          "[screen][join][save-sync][req:general/arriving-later:R3][req:general/arriving-later:R5]")
{
    FakeInventory a, b;
    FakeCopies hosts, guests;
    FakeSave writer{a, hosts}, reader{b, guests};
    FakeScenes home, away;
    FixtureGame host{world, ana, ana, first, {.inventory = a, .copies = &hosts, .saves = &writer, .scenes = &home}};
    Game guest{world, ben, ana, second, {.inventory = b, .copies = &guests, .saves = &reader, .scenes = &away}};
    REQUIRE(host.Join(ana, {first}));
    uint64_t now = 1000;
    const auto frames = [&](int count) {
        while (count-- > 0)
        {
            now += 50;
            for (auto& packet : guest.Outgoing())
                host.Bind(ben).Receive(std::move(packet.bytes));
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
                guest.Bind(ana).Receive(std::move(packet.bytes));
            guest.UpdateAt(now);
            host.BetweenFrames();
            guest.BetweenFrames();
            hosts.Render();
            guests.Render();
        }
    };
    const ScreenEffect dark{.op = ScreenOp::Image, .form = 0xf756e, .strength = 1.f};
    enum class Fade : uint8_t { Solo, Shared, Private, Replaced };
    const auto source = GENERATE(Fade::Solo, Fade::Shared, Fade::Private, Fade::Replaced);
    if (source == Fade::Solo)
        home.images[dark.form] = {};
    else
    {
        auto owner = quest;
        owner.cause.personal = source == Fade::Private;
        REQUIRE(host.ScreenInput()->Post(owner, dark));
    }
    frames(4);
    writer.onSave = [&] { away.images = home.images; };
    REQUIRE(host.Enter(ben, {CharacterId{802}, second}));
    frames(4);
    REQUIRE(writer.saves == 1);
    REQUIRE(away.images.contains(dark.form));

    if (source != Fade::Private)
    {
        auto stop = dark;
        stop.release = true;
        REQUIRE(host.ScreenInput()->Post(quest, stop));
        frames(4);
        REQUIRE(home.images.empty());
    }
    if (source == Fade::Replaced)
    {
        auto dim = dark;
        dim.strength = .25f;
        REQUIRE(host.ScreenInput()->Post(quest, dim));
        frames(4);
    }
    constexpr uint32_t personal = 0x4e77d;
    away.images[personal] = {}; // The guest's own load script.
    host.Files({writer.key, writer.saved});
    frames(32);
    REQUIRE(guest.Entry().phase == EntryPhase::Ready);
    const bool replaced = source == Fade::Replaced;
    CHECK(home.images.contains(dark.form) == (source == Fade::Private || replaced));
    CHECK(away.images.contains(dark.form) == replaced);
    if (replaced)
    {
        REQUIRE(away.played.size() == 1);
        CHECK(away.played.front().strength == .25f);
        CHECK(away.played.front().resume == 0.f);
    }
    CHECK(away.images.contains(personal));
    CHECK(away.imageStarts == 0);
}

TEST_CASE_METHOD(SceneGames, "The word wall shakes every screen on its timer but only the doer's on a direct call",
                 "[screen][questions][req:party/the-partys:R10]")
{
    const auto calls = host.ScriptInput();
    const ScreenEffect shake{.op = ScreenOp::Shake, .strength = 0.5f, .duration = 2.f};
    vm->Post(lever, shake);
    Frames();
    CHECK(home.played.empty());
    REQUIRE(away.played == std::vector{shake});
    calls->Registered(55, {UpdateEvent::RealTime, Registration::Once}, lever.cause);
    const auto tick = calls->Event({55, "OnUpdate"}, {});
    REQUIRE(tick);
    REQUIRE(tick->line.player == ben);
    REQUIRE(tick->timer);
    vm->Post({*tick, 55}, shake);
    Frames();
    CHECK(home.played == std::vector{shake});
    CHECK(away.played == std::vector{shake, shake});
    auto own = *tick;
    own.personal = true;
    vm->Post({own, 55}, shake);
    Frames();
    CHECK(home.played.size() == 1);
    CHECK(away.played.size() == 3);
}

TEST_CASE_METHOD(SceneGames, "The host's story holds both screens until it ends even if the guest leaves",
                 "[screen][cutscene][req:party/the-partys:R10][req:general/once:R1]")
{
    guest.ScreenInput()->Post(quest, take);
    Frames();
    REQUIRE(home.played.empty());
    REQUIRE(away.played.empty());
    const auto stage = ScriptInvocation{host.ScriptInput()->View(), lever.cause}.Plan({{"Quest", "SetStage"}});
    vm->Post({stage.cause, 55}, take);
    Frames();
    CHECK(home.view.enabled == (UINT32_MAX & ~(walk | fight)));
    CHECK(away.view.enabled == home.view.enabled);
    REQUIRE(guest.ReleaseWorld());
    CHECK(away.view.enabled == UINT32_MAX);
    host.Leave(ben);
    host.UpdateAt(0);
    host.BetweenFrames();
    CHECK_FALSE(home.view.enabled & walk);
    vm->Post({stage.cause, 55}, give);
    for (int i = 0; i < 4; ++i)
    {
        host.UpdateAt(0);
        host.BetweenFrames();
    }
    CHECK(home.view.enabled == UINT32_MAX);
    CHECK(home.played == std::vector{take, give});
}

TEST_CASE_METHOD(SceneGames, "A lone combat restriction stays local when a cutscene takes movement",
                 "[cutscene][screen][req:party/the-partys:R10]")
{
    vm->Post(quest, {.op = ScreenOp::Controls, .flags = fight});
    vm->Post(quest, {.op = ScreenOp::Controls, .flags = walk});
    Frames();
    CHECK(home.view.enabled == (UINT32_MAX & ~(walk | fight)));
    CHECK(away.view.enabled == (UINT32_MAX & ~walk));
    vm->Post(quest, give);
    Frames();
    CHECK(home.view.enabled == UINT32_MAX);
    CHECK(away.view.enabled == UINT32_MAX);
    auto forced = quest;
    forced.cause.story = true;
    vm->Post(forced, {.op = ScreenOp::Controls, .flags = fight});
    Frames();
    CHECK_FALSE(away.view.enabled & fight);
}

TEST_CASE_METHOD(SceneGames, "Remove on a form stops the quest's zero-strength outro on every screen",
                 "[screen][cutscene][req:party/the-partys:R10]")
{
    const ScreenEffect outro{.op = ScreenOp::Image, .form = 0xef961, .strength = 0.f};
    const ScreenEffect stop{.op = ScreenOp::Image, .release = true, .form = outro.form};
    const SceneSource direct{{world}, outro.form, true};
    REQUIRE(vm->Post(quest, outro));
    Frames();
    REQUIRE(home.images.contains(outro.form));
    REQUIRE(away.images.contains(outro.form));

    SECTION("A form call has no quest frame")
    {
        REQUIRE(vm->Post(direct, stop));
    }
    SECTION("Two scripts give back only their own holds")
    {
        REQUIRE(vm->Post(other, outro));
        Frames();
        REQUIRE(vm->Post(quest, stop));
        Frames();
        REQUIRE(vm->Post(quest, stop));
        Frames();
        CHECK(home.images.contains(outro.form));
        CHECK(away.images.contains(outro.form));
        REQUIRE(vm->Post(other, stop));
    }
    Frames();
    CHECK(home.images.empty());
    CHECK(away.images.empty());
}

TEST_CASE_METHOD(SceneGames, "A shake and FadeToBlack image arrive and clear with or without a control hold",
                 "[cutscene][screen][req:party/the-partys:R10]")
{
    const bool held = GENERATE(false, true);
    const ScreenEffect dark{.op = ScreenOp::Image, .form = 0xf756e, .strength = 1.f};
    const ScreenEffect shake{.op = ScreenOp::Shake, .strength = 0.5f, .duration = 2.f};
    if (held)
        vm->Post(quest, take);
    vm->Post(quest, dark);
    vm->Post(quest, shake);
    Frames();
    REQUIRE(away.played == home.played);
    REQUIRE(away.played.size() == (held ? 3 : 2));
    CHECK(away.played[held ? 1 : 0] == dark);
    CHECK(away.played.back() == shake);
    CHECK(away.view.enabled == (held ? UINT32_MAX & ~(walk | fight) : UINT32_MAX));
    auto stop = dark;
    stop.release = true;
    vm->Post(quest, stop);
    Frames();
    CHECK(away.played.back() == stop);
    CHECK(home.played.back() == stop);
    if (held)
        vm->Post(quest, give);
    Frames();
    CHECK(home.view.enabled == UINT32_MAX);
    CHECK(away.view.enabled == UINT32_MAX);
}

TEST_CASE_METHOD(SceneGames, "A shared scene and private scene release movement, fighting and menus in either order",
                 "[cutscene][screen][req:party/the-partys:R10]")
{
    const bool localFirst = GENERATE(false, true);
    const SceneSource own{{world, lever.cause.line, -1, true}, quest.owner};
    ScreenEffect controls{.op = ScreenOp::Controls, .flags = walk | fight | Control::menus};
    vm->Post(quest, controls);
    guest.ScreenInput()->Post(own, controls);
    Frames();
    REQUIRE(home.view.enabled == 0xfffffabe);
    REQUIRE(away.view.enabled == home.view.enabled);
    controls.release = true;
    const auto release = [&](bool local) {
        if (local)
            guest.ScreenInput()->Post(own, controls);
        else
            vm->Post(quest, controls);
        Frames();
    };
    release(localFirst);
    CHECK(away.view.enabled == 0xfffffabe);
    CHECK(home.view.enabled == (localFirst ? 0xfffffabe : UINT32_MAX));
    release(!localFirst);
    CHECK(away.view.enabled == UINT32_MAX);
    CHECK(home.view.enabled == UINT32_MAX);
}

TEST_CASE_METHOD(SceneGames, "A story idle or graph event plays on each player once even when it named a copy",
                 "[cutscene][body][req:party/who-the-player-is:R6]")
{
    constexpr uint32_t copy = 0xff001234;
    const ScriptView view{world, ana, ana, {{ana, first}, {ben, second, ActorKey{world, second, copy, 1}}}};
    const auto target = GENERATE(0x14U, 0xff001234U);
    const ScreenEffect idle{.op = ScreenOp::Idle, .form = 0x10deb8};
    const ScreenEffect animation{.op = ScreenOp::Animation, .text = "IdleForceDefaultState"};
    REQUIRE(quest.Part(view, target) == PlayerPart::Party);
    CHECK(quest.Part(view, 0x13486) == PlayerPart::Original);
    CHECK(quest.Part(view, copy + 1) == PlayerPart::Original);
    for (const auto& effect : {idle, animation})
    {
        REQUIRE(home.Play(effect, nullptr)); // The world VM ran its native on the host's own player.
        vm->Post(quest, effect);
    }
    Frames();
    REQUIRE(home.played == std::vector{idle, animation});
    CHECK(away.played == home.played);
    CHECK(home.targets.empty());
    CHECK(away.targets.empty());
    vm->Post(quest, {.op = ScreenOp::Idle, .form = copy});
    vm->Post(quest, {.op = ScreenOp::Animation});
    Frames();
    CHECK(away.played == home.played);
}

TEST_CASE_METHOD(SceneGames, "A lever stages its guest's bleedout and recovery in order on that guest alone",
                 "[cutscene][body][req:party/who-the-player-is:R6]")
{
    constexpr uint32_t copy = 0xff001234;
    ScriptView view{world, ana, ana, {{ana, first}, {ben, second, ActorKey{world, second, copy, 1}}}};
    REQUIRE(lever.Part(view, copy) == PlayerPart::Guest);
    CHECK(lever.Part(view, 0x14) == PlayerPart::Guest);
    view.party.back().travelling = true;
    CHECK(lever.Part(view, copy) == PlayerPart::Ignore);
    CHECK(lever.Part(view, copy, true) == PlayerPart::Guest);
    view.party.back().travelling = false;
    auto story = lever.cause;
    story.story = true;
    CHECK(SceneSource{story}.Part(view, copy) == PlayerPart::Party);
    const ScreenEffect start{.op = ScreenOp::Animation, .text = "BleedOutStart"};
    const ScreenEffect stop{.op = ScreenOp::Animation, .text = "BleedOutStop"};
    vm->Post(lever, start);
    vm->Post(lever, stop);
    Frames();
    CHECK(home.played.empty());
    REQUIRE(away.played.size() == 2);
    CHECK(away.played[0].target == second);
    CHECK(away.played[0].text == start.text);
    CHECK(away.played[1].text == stop.text);
    view.party.pop_back();
    CHECK(lever.Part(view, 0x14) == PlayerPart::Ignore);
}

TEST_CASE_METHOD(SceneGames, "Private PlayIdle reports acceptance only while the current world can take the call",
                 "[cutscene][body][req:party/who-the-player-is:R6]")
{
    const ScreenEffect idle{.op = ScreenOp::Idle, .form = 0x10deb8};
    REQUIRE(vm->Post(lever, idle));
    CHECK_FALSE(vm->Post(lever, {.op = ScreenOp::Idle, .form = 0xff000123}));
    CHECK_FALSE(vm->Post({}, idle));
    Frames();
    REQUIRE(away.played.size() == 1);
    CHECK(away.played.front().form == idle.form);
    CHECK(away.played.front().target == second);
    CHECK(home.played.empty());
    REQUIRE(host.ReleaseWorld());
    CHECK_FALSE(vm->Post(lever, idle));
}

TEST_CASE_METHOD(SceneGames, "Only the host player's scene puts guests under a scene package",
                 "[cutscene][scene][req:party/who-the-player-is:R6][req:party/the-partys:R10]")
{
    // The third player's report goes through that player's own authenticated request route.
    TalkGame thirdGame{cy, third};
    otherGuest = &thirdGame.game;
    REQUIRE(host.Join(cy, {third}));
    Frames();
    const auto report = [&](const ActorReport& actor) {
        thirdGame.game.Actors().Report(actor);
        for (auto& packet : thirdGame.game.Outgoing())
            host.Bind(cy).Receive(std::move(packet.bytes));
        Frames();
    };
    auto held = Dressed(third);
    held.state.scene = 0x1234;
    held.state.package = 0x5678;
    report(held);
    REQUIRE(guest.Actors().Status()->actors.at(third.actor).record.actor.state.scene == held.state.scene);
    CHECK_FALSE(away.view.driven);
    held.body = first;
    host.Movement().Change({MotionChange::Start, {first, {}, 800, {away.player.cell}}});
    away.busyPlayer = true;
    host.Actors().Report(held);
    Frames();
    CHECK_FALSE(away.view.driven);
    away.busyPlayer = false;
    Frames();
    REQUIRE(away.view.driven);
    REQUIRE(away.player.running.form == 0x5678);
    CHECK(away.starts == 1);
    CHECK_FALSE(home.view.driven);
    report(Dressed(third));
    CHECK(away.view.driven);
    SECTION("A new package with the same form belongs to Skyrim")
    {
        ++away.player.running.data;
        REQUIRE(guest.ReleaseWorld());
        CHECK_FALSE(away.view.driven);
        CHECK(away.player.running.form == held.state.package);
        CHECK(away.stops == 0);
    }
    SECTION("The guest still owns the running package")
    {
        SECTION("The host's scene ends")
        {
            away.busyPlayer = true;
            host.Actors().Report(Dressed(first));
            Frames();
            CHECK(away.view.driven);
            away.busyPlayer = false;
            Frames();
        }
        SECTION("The host dies during the walk")
        {
            host.SetPlayer(ana, {first, false});
            Frames();
        }
        SECTION("A guest's death reaches the session before its native ragdoll")
        {
            guest.Actors().Report(Dressed(second));
            Frames();
            host.SetPlayer(ben, {second, false});
            Frames();
        }
        SECTION("Disconnect releases the player's scene")
        {
            REQUIRE(guest.ReleaseWorld());
        }
        SECTION("A second package replaces the first without taking a script's hold")
        {
            vm->Post(quest, {.op = ScreenOp::Driven});
            ++held.state.package;
            host.Actors().Report(held);
            Frames();
            CHECK(away.player.running.form == held.state.package);
            CHECK(away.starts == 2);
            host.Actors().Report(Dressed(first));
            Frames();
            CHECK(away.view.driven);
            CHECK(away.player.running.form == 0);
            vm->Post(quest, {.op = ScreenOp::Driven, .release = true});
            Frames();
        }
        CHECK_FALSE(away.view.driven);
        CHECK(away.player.running.form == 0);
        CHECK(away.stops == away.starts);
    }
}

TEST_CASE_METHOD(SceneGames, "A walk waits for the host's cell and yields to the guest's native activity",
                 "[scene][cutscene][req:party/who-the-player-is:R6]")
{
    auto actor = Dressed(first);
    actor.state.scene = 0x1234;
    actor.state.package = 0x5678;
    host.Actors().Report(actor);
    Frames(12);
    CHECK_FALSE(away.view.driven); // The copy can spawn beside us before the host has sent its place.
    const auto ready = away.player;
    host.Movement().Change({MotionChange::Start, {first, {}, 800, {ready.cell}}});
    SECTION("Across the door")
    {
        away.player.cell = SubjectId{222};
    }
    SECTION("Dead")
    {
        away.player.dead = true;
    }
    SECTION("On horseback")
    {
        away.player.mounted = true;
    }
    SECTION("In a kill move")
    {
        away.player.paired = true;
    }
    SECTION("At a workbench")
    {
        away.player.menu = MenuInput::Taken;
    }
    SECTION("Waiting to travel")
    {
        away.player.travelling = true;
    }
    SECTION("Recovering from a fall")
    {
        away.player.knocked = true;
    }
    SECTION("Another running package")
    {
        away.player.running.form = 0x4123;
    }
    Frames();
    CHECK_FALSE(away.view.driven);
    CHECK(away.starts == 0);
    away.player = ready;
    Frames();
    REQUIRE(away.view.driven);
    REQUIRE(away.player.running.form == actor.state.package);
    away.player.mounted = true;
    Frames();
    CHECK_FALSE(away.view.driven);
    CHECK(away.player.running.form == 0);
    CHECK(away.starts == 1);
    CHECK(away.stops == 1);
    host.Actors().Report(Dressed(first));
    Frames();
    away.player = ready;
    Frames();
    CHECK(away.starts == 1);
}

TEST_CASE_METHOD(SceneGames, "A story walk reaches an attached exterior across the grid boundary",
                 "[scene][cutscene][req:party/who-the-player-is:R6]")
{
    // Generated Tamriel cells (1, -2) and (0, -2). The games' local FF reference numbers differ.
    constexpr SubjectId field{0x0000003c0001fffeULL}, edge{0x0000003c0000fffeULL};
    auto actor = Dressed(first);
    actor.state.scene = 0x1234;
    actor.state.package = 0x5678;
    away.player.cell = field;
    host.Actors().Report(actor);
    host.Movement().Change({MotionChange::Start, {first, {}, 800, {field, 4098, -4100}}});
    Frames(8);
    REQUIRE(away.player.running.form == actor.state.package);
    away.player.cell = edge;
    away.player.attachedExterior = field;
    Frames();
    CHECK(away.view.driven);
    CHECK(away.starts == 1);
    CHECK(away.stops == 0);
    away.player.attachedExterior = {};
    Frames();
    CHECK_FALSE(away.view.driven);
    CHECK(away.stops == 1);
    away.player.attachedExterior = SubjectId{0x0000003d0001fffeULL};
    Frames();
    CHECK_FALSE(away.view.driven);
    CHECK(away.starts == 1);
}

TEST_CASE_METHOD(SceneGames, "A live item menu takes the player out of a walk without closing the menu",
                 "[scene][cutscene][req:party/who-the-player-is:R6][req:party/each-players-own:R8]")
{
    auto actor = Dressed(first);
    actor.state.scene = 0x1234;
    actor.state.package = 0x5678;
    away.player.menu = MenuInput::Unavailable;
    host.Actors().Report(actor);
    host.Movement().Change({MotionChange::Start, {first, {}, 800, {away.player.cell}}});
    Frames(8);
    CHECK(away.starts == 0);
    away.player.menu = MenuInput::Free;
    Frames();
    REQUIRE(away.view.driven);
    away.player.menu = MenuInput::Unavailable;
    Frames();
    CHECK(away.starts == 1);
    CHECK(away.stops == 0);
    away.player.menu = MenuInput::Taken;
    Frames();
    CHECK_FALSE(away.view.driven);
    CHECK(away.stops == 1);
    CHECK(away.player.running.form == 0);
    ++actor.state.package;
    host.Actors().Report(actor);
    Frames(40);
    CHECK(away.starts == 1);
    CHECK(away.player.menu == MenuInput::Taken);
    away.player.menu = MenuInput::Free;
    Frames();
    CHECK(away.starts == 2);
    CHECK(away.player.running.form == actor.state.package);
}
