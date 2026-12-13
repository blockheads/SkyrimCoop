#include <Messages/CopyMessages.h>
#include <Messages/StoryCallMessages.h>
#include <array>
#include <deque>
#include <fake/ActorGames.h>
#include <fake/FakeScenes.h>
#include <fake/FakeScripts.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>
#include <fake/TravelGames.h>
#include <game/GameInput.h>
#include <optional>
#include <scripts/DirectTypes.h>
#include <scripts/rules/Invocation.h>
#include <vector>

using namespace Coop;
using namespace Coop::Tests;

namespace
{
constexpr SightQuestion wall{{{}, 0x709d4}};
constexpr uint64_t trigger = 0xffff00001234;

struct Watchers
{
    FakeInventory homeBag, awayBag;
    FakeCopies homeActors, awayActors;
    FakeScripts home, away;
    FakeWorld homeWorld, awayWorld;
    FakeScenes homeScreen, awayScreen;
    FixtureGame host{world, ana, ana, first,
                     {.inventory = homeBag, .copies = &homeActors, .objects = &homeWorld, .scripts = &home,
                      .scenes = &homeScreen}};
    Game guest{world, ben, ana, second,
               {.inventory = awayBag, .copies = &awayActors, .objects = &awayWorld, .scripts = &away,
                .scenes = &awayScreen}};
    std::shared_ptr<ScriptCallbacks> vm = host.ScriptInput();
    uint64_t now{1000};

    Watchers()
    {
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}));
        homeActors.player = Dressed(first);
        awayActors.player = Dressed(second);
        Frames(12);
        REQUIRE(vm->View()->party.size() == 2);
        REQUIRE(homeActors.actors.contains(second.actor));
    }

    void Frames(int aCount, bool aHold = false)
    {
        for (int i = 0; i < aCount; ++i)
        {
            now += 25;
            if (!aHold)
                for (auto& packet : guest.Outgoing())
                    host.Bind(ben).Receive(std::move(packet.bytes));
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
                guest.Bind(ana).Receive(std::move(packet.bytes));
            guest.UpdateAt(now);
            host.BetweenFrames();
            guest.BetweenFrames();
        }
    }

    std::optional<bool> Ask(bool aHost = false)
    {
        return vm->sight.Read(*vm->View(), wall, aHost);
    }

    double Distance(ActorLife aOnly = {})
    {
        SpatialAnswer answer(SpatialQuestion::Condition(1).test);
        const auto view = vm->View();
        for (const auto& person : view->party)
            if (SpatialQuestion::Includes(person, aOnly))
            {
                if (person.player == ana)
                    answer.Include(1900.);
                else if (person.copy && homeActors.actors.at(person.body.actor).key == person.copy)
                    answer.Include(100.);
            }
        return answer.value;
    }
};
} // namespace

TEST_CASE_METHOD(Watchers, "Only the guest is close enough for WIAdditem03Say and the siege scene's first alternative",
                 "[questions][conditions][req:party/who-the-player-is:R3][req:party/which-player:R3]")
{
    // PACK 0010FE01 (<750), SCEN 00106E33 (<1500 OR ...), QUST 0009BB27 (<= a global).
    const auto range = static_cast<float>(Distance());
    CHECK_FALSE(DirectTest::Passes(static_cast<float>(Distance(first)), 4, 750.f));
    CHECK(DirectTest::Passes(range, 4, 750.f));
    CHECK(DirectTest::Passes(range, 4, 1500.f));
    CHECK(DirectTest::Passes(range, 5, 100.f));
    CHECK_FALSE(DirectTest::Passes(range, 2, 700.f)); // C00VilkasTrainInTrainingYard
    const auto view = vm->View();
    const auto event = SpatialQuestion::Event(*view, 7, std::array{homeActors.actors.at(second.actor).key.form});
    REQUIRE(event);
    CHECK(event->line.character == second);
    CHECK_FALSE(SpatialQuestion::Party(*event));
    host.SetPlayer(ben, {second, false});
    Frames(2);
    CHECK(Distance() == 1900.);
    host.Leave(ben);
    Frames(2);
    CHECK(Distance() == 1900.);
}

TEST_CASE_METHOD(Watchers, "Only a confirmed last loss opens a nobody-sees-it scene",
                 "[questions][conditions][sight][req:party/who-the-player-is:R3]")
{
    away.visible = true;
    CHECK_FALSE(Ask().has_value());
    Frames(44, true); // More than a second without the first answer is still unknown.
    REQUIRE_FALSE(away.checks.empty());
    CHECK(away.checks.front() == wall.target);
    CHECK_FALSE(Ask().has_value());
    Frames(2);
    CHECK(Ask() == true);
    Frames(54);
    REQUIRE(Ask() == true);
    // The guest looks away. Hold its answer across the three-second renewal and the next second.
    away.visible = false;
    for (int i = 0; i < 16; ++i)
    {
        Frames(4, true);
        CHECK(Ask() == true);
    }
    Frames(3);
    CHECK(Ask() == false);
    CHECK(Ask(true) == true);
    CHECK(home.checks.empty());
}

TEST_CASE_METHOD(Watchers, "A hitch before the first camera request does not spend a new script's wait",
                 "[questions][sight][req:party/who-the-player-is:R3]")
{
    constexpr WaitingStack stack{81, 4, 12};
    away.visible = true;
    now += 2500; // A call from the VM arrives just before the first frame back.
    REQUIRE_FALSE(Ask().has_value());
    REQUIRE(vm->sight.Wait(stack, wall) == ScriptPost::Queued);
    Frames(1);
    CHECK(home.returns.empty());
    Frames(4);
    REQUIRE(home.returns.size() == 1);
    CHECK(home.returns.front() == std::pair{stack, true});
    CHECK(host.SavingRecords());
}

TEST_CASE_METHOD(Watchers, "Two scripts waiting on the same camera keep their own deadlines",
                 "[questions][sight][req:party/who-the-player-is:R3]")
{
    constexpr WaitingStack firstCall{71, 1, 12}, later{72, 2, 12};
    away.visible = true;
    REQUIRE_FALSE(Ask().has_value());
    REQUIRE(vm->sight.Wait(firstCall, wall) == ScriptPost::Queued);
    Frames(1, true); // Measure from dispatch, including the case where the preceding frame stalled.
    REQUIRE_FALSE(away.checks.empty());
    Frames(36, true);
    REQUIRE(vm->sight.Wait(later, wall) == ScriptPost::Queued);
    Frames(3, true);
    REQUIRE(home.returns.empty());
    Frames(1); // The shared reply arrives at the first call's deadline.
    REQUIRE(home.returns.size() == 2);
    CHECK(home.returns[0] == std::pair{firstCall, false});
    CHECK(home.returns[1] == std::pair{later, true});
    CHECK(Ask() == true);
}

TEST_CASE_METHOD(Watchers, "An unavailable viewer does not report losing sight of a wall",
                 "[questions][conditions][sight][req:party/who-the-player-is:R3]")
{
    away.visible.reset(); // No live player camera in this sample.
    REQUIRE_FALSE(Ask().has_value());
    Frames(8);
    CHECK_FALSE(Ask().has_value());
    away.visible = true;
    Frames(8);
    REQUIRE(Ask() == true);
    away.visible.reset();
    Frames(8);
    CHECK(Ask() == true);
    away.visible = false;
    Frames(8);
    CHECK(Ask() == false);
}

TEST_CASE_METHOD(Watchers, "Continuous sight changes survive a round trip longer than every renewal",
                 "[questions][conditions][sight][req:party/who-the-player-is:R3]")
{
    away.visible = true;
    REQUIRE_FALSE(Ask().has_value());
    Frames(4);
    REQUIRE(Ask() == true);

    // Hold every guest packet for 3.1 seconds on the ordered channel. A new request
    // crosses each reply in flight. The last observed state must eventually change.
    std::deque<std::vector<Packet>> replies;
    for (const bool visible : {false, true, false})
    {
        away.visible = visible;
        for (int i = 0; i < 140; ++i)
        {
            replies.push_back(guest.Outgoing());
            if (replies.size() > 124)
            {
                for (auto& packet : replies.front())
                    host.Bind(ben).Receive(std::move(packet.bytes));
                replies.pop_front();
            }
            Frames(1, true);
            static_cast<void>(Ask());
        }
        CHECK(Ask() == visible);
    }
}

TEST_CASE_METHOD(Watchers, "A script asking whether the guest sees the host uses the guest camera",
                 "[questions][sight][req:party/who-the-player-is:R3][req:features/world:E7]")
{
    const auto view = vm->View();
    const uint32_t viewer = homeActors.actors.at(second.actor).key.form;
    const ScriptCause deed{world, {{}, {}, ben, second}};
    const auto query = ScriptQuestion::Ask(*view, deed, NativeTask::Sight, viewer, 0x14);
    REQUIRE(query.test == SpatialTest::Sight);
    REQUIRE(query.subject);
    REQUIRE(query.only == second);
    const SightQuestion sight{SightQuestion::Target(*view, 0x14), query.only};
    REQUIRE(sight.target.body == first);
    REQUIRE_FALSE(vm->sight.Read(*view, sight, true).has_value());
    away.visible = false;
    Frames(5);
    CHECK(vm->sight.Read(*view, sight, true) == false);
    away.visible = true;
    Frames(8);
    CHECK(vm->sight.Read(*view, sight, false) == true);
    REQUIRE_FALSE(away.checks.empty());
    CHECK(away.checks.back() == sight.target);

    // Changing a hand can leave the model visible while the equipment update waits.
    const auto key = awayActors.actors.at(first.actor).key;
    const auto checked = away.checks.size();
    awayActors.refuse = BuildStep::Hands;
    auto changed = Dressed(first);
    changed.hands.leftSpell = 0;
    homeActors.player = changed;
    host.Actors().Report(changed);
    Frames(12);
    const auto shown = guest.Actors().Status();
    REQUIRE(shown->actors.at(first.actor).binding == key);
    REQUIRE_FALSE(shown->actors.at(first.actor).ready);
    CHECK(away.checks.size() > checked);
    CHECK(vm->sight.Read(*view, sight, false) == true);
}

TEST_CASE_METHOD(Watchers, "A camera request can follow the new player life in the same batch",
                 "[questions][conditions][sight][req:party/who-the-player-is:R3]")
{
    const ActorLife next{second.actor, LifeId{2}};
    REQUIRE(next != second);
    Session wire(world, ana, ana);
    REQUIRE(wire.Admit(ana));
    REQUIRE(wire.Admit(ben));
    HostOutput out(wire);
    out.SendTo(ben, MessageFrom<NotifyPlayerLife>(next));
    out.SendTo(ben, MessageFrom<NotifyCheckSight>({ActionId{10}, second, {{}, 0x709d5}}));
    out.SendTo(ben, MessageFrom<NotifyCheckSight>({ActionId{11}, next, wall.target}));
    for (auto& packet : wire.Outgoing())
        guest.Bind(ana).Receive(std::move(packet.bytes));

    awayActors.player = Dressed(next);
    away.visible = true;
    guest.UpdateAt(now + 25);
    guest.BetweenFrames();
    CHECK(away.checks == std::vector{wall.target});
}

TEST_CASE_METHOD(Watchers, "A one-shot condition cannot replay an event when a guest's first sight reply arrives",
                 "[questions][conditions][sight][req:party/who-the-player-is:R3]")
{
    away.visible = true;
    // One synchronous list walk. No schedule, VM wait or automatic second event.
    const auto event = Ask();
    REQUIRE_FALSE(event.has_value());
    Frames(8);
    CHECK_FALSE(vm->sight.Waiting());
    CHECK(home.returns.empty());
    CHECK(Ask() == true); // Only an explicit later walk can use the new result.
    Frames(168);
    CHECK(away.checks.size() == 40); // Four seconds of sampling for one unrenewed watch.
    REQUIRE_FALSE(Ask().has_value());
    Frames(5);
    CHECK(Ask() == true);
    CHECK(home.returns.empty());
}

TEST_CASE_METHOD(Watchers, "A Papyrus call waits once for a guest camera, then the wall polls without a new wait",
                 "[questions][sight][req:party/who-the-player-is:R3]")
{
    constexpr WaitingStack stack{71, 15, 12};
    const uint32_t copy = homeActors.actors.at(second.actor).key.form;
    const ScriptCause deed{world, {{}, {}, ben, second}};
    vm->Query(10, deed, trigger, {});
    vm->Start(10, stack.instance);
    const auto invocation = vm->Native(stack.instance, trigger);
    const auto& view = invocation.view;
    const auto plan = invocation.Plan({{"Actor", "HasLOS"}, copy});
    REQUIRE_FALSE(plan.suppress);
    REQUIRE(plan.cause.line.player == ben);
    const auto direct = ScriptQuestion::Ask(*view, plan.cause, plan.task, copy, wall.target.placed);
    REQUIRE(direct.test == SpatialTest::Sight);
    REQUIRE(direct.subject);
    REQUIRE(direct.only == second);
    const SightQuestion question{wall.target, direct.only};
    CHECK_FALSE(vm->sight.Read(*view, question, true).has_value());
    REQUIRE(vm->sight.Wait(stack, question) == ScriptPost::Queued);
    away.visible = false; // A live camera cannot see this target.
    Frames(5);
    REQUIRE(home.returns.size() == 1);
    CHECK(home.returns.front() == std::pair{stack, false});
    CHECK_FALSE(vm->sight.Waiting());
    CHECK(vm->sight.Read(*view, question, true) == false);
    away.visible = true;
    Frames(8);
    CHECK(vm->sight.Read(*view, question, true) == true);

    vm->Registered(trigger, RegistrationFor("RegisterForSingleUpdate"), deed);
    const auto tick = vm->Event({trigger, "OnUpdate"}, {});
    REQUIRE(tick);
    REQUIRE(tick->timer);
    CHECK(ScriptQuestion::Ask(*view, *tick, plan.task, copy, wall.target.placed).only == ActorLife{});
    CHECK(Ask() == true);
    CHECK(Distance() == 100.);
    Frames(8);
    CHECK(home.returns.size() == 1);
}

TEST_CASE_METHOD(Watchers, "A late camera answer cannot wake a new stack with the same number",
                 "[questions][sight][req:general/once:R4]")
{
    constexpr WaitingStack old{71, 15, 12}, next{71, 16, 12};
    away.visible = true;
    REQUIRE_FALSE(Ask().has_value());
    REQUIRE(vm->sight.Wait(old, wall) == ScriptPost::Queued);
    Frames(4, true);
    REQUIRE_FALSE(away.checks.empty());
    vm->End(old.instance);
    REQUIRE_FALSE(vm->sight.Waiting());

    const SightQuestion door{{{}, 0x709d5}};
    REQUIRE_FALSE(vm->sight.Read(*vm->View(), door, false).has_value());
    REQUIRE(vm->sight.Wait(next, door) == ScriptPost::Queued);
    SECTION("The guest's wall reply arrives before the door check")
    {
        away.visible = false;
        Frames(1);
        REQUIRE(Ask() == true);
        CHECK(home.returns.empty());
        Frames(8);
        CHECK(vm->sight.Read(*vm->View(), door, false) == false);
        CHECK(home.returns == std::vector{std::pair{next, false}});
        CHECK_FALSE(vm->sight.Waiting());
    }
    SECTION("Leaving defaults only the live wait")
    {
        REQUIRE(host.ReleaseWorld());
        CHECK(vm->sight.Wait(old, wall) == ScriptPost::Refused);
        REQUIRE(host.ReleaseWorld());
        CHECK(home.returns == std::vector{std::pair{next, false}});
    }
    SECTION("Replacing the world discards even a wait racing shutdown")
    {
        host.AbandonWorld();
        REQUIRE(host.ReleaseWorld());
        CHECK(vm->sight.Wait(old, wall) == ScriptPost::Replaced);
        CHECK(home.returns.empty());
    }
}

TEST_CASE_METHOD(Watchers, "A departed viewer releases a waiting read and a late yes cannot resurrect visibility",
                 "[questions][sight][req:party/who-the-player-is:R3]")
{
    away.visible = true;
    CHECK_FALSE(Ask().has_value());
    constexpr WaitingStack stack{26, 18, 12};
    REQUIRE(vm->sight.Wait(stack, wall) == ScriptPost::Queued);
    Frames(4, true);
    REQUIRE_FALSE(away.checks.empty());
    host.Leave(ben);
    Frames(4);
    REQUIRE(home.returns.size() == 1);
    CHECK(home.returns.front() == std::pair{stack, false});
    CHECK(Ask() == false);
    CHECK_FALSE(vm->sight.Waiting());
}

TEST_CASE_METHOD(Watchers, "A guest holding for entry accepts no camera work",
                 "[questions][sight][req:general/arriving-later:R4]")
{
    GameInput input;
    input.PublishLife(guest);
    input.playing = true;
    REQUIRE(input.ActiveScripts());
    input.replaced = true;
    CHECK_FALSE(input.ActiveScripts());
    guest.WaitForEntry();
    CHECK_FALSE(Ask().has_value());
    Frames(4);
    CHECK(away.checks.empty());
    CHECK_FALSE(Ask().has_value());
    Frames(44);
    CHECK_FALSE(Ask().has_value());
}

TEST_CASE_METHOD(Watchers, "A word wall can take the host's sight and a different player's distance",
                 "[questions][sight][req:party/who-the-player-is:R3][req:party/which-player:R5]")
{
    away.visible = false;
    CHECK(Ask(true) == true);
    Frames(3);
    CHECK(Ask(false) == false);
    CHECK(Ask(true) == true);
    CHECK(Distance(first) > 400.);
    CHECK(Distance() < 400.);
    CHECK_FALSE(vm->sight.Waiting());
}

TEST_CASE_METHOD(Watchers, "A guest alone in the Bleak Falls trigger starts one host loop and one wall change",
                 "[world][scripts][questions][sight][req:party/who-the-player-is:R3][req:general/once:R1]")
{
    constexpr uint64_t box = 0xffff000709d2;
    constexpr uint32_t shout = 0x7096d, enabler = 0x493b7;
    for (auto* game : {&homeWorld, &awayWorld})
    {
        game->globals[shout] = {shout, 0.f};
        game->Put(enabler, ObjectKind::Activator).state.flags.disabled = true;
    }
    const auto copy = homeActors.actors.at(second.actor).key.form;
    const ScriptCause moved{world, {{}, {}, ana, first}};
    const auto enter = vm->Event({box, "OnTriggerEnter"}, moved);
    REQUIRE(enter);
    CHECK_FALSE(guest.ScriptInput()->Event({box, "OnTriggerEnter"}, {}));
    vm->Query(10, enter, box, std::array{copy});
    vm->Start(10, 11);
    REQUIRE(vm->SamePlayer(11, copy, 0x14));
    const auto player = vm->Native(11, box).Plan({{"Game", "GetPlayer"}});
    REQUIRE(player.cause.line.character == second);
    vm->Registered(box, RegistrationFor("RegisterForSingleUpdate"), player.cause);
    vm->End(11);
    Frames(20);
    const auto tick = vm->Event({box, "OnUpdate"}, {});
    REQUIRE(tick);
    REQUIRE(tick->timer);
    CHECK(tick->line.character == second);
    const auto query = ScriptQuestion::Ask(*vm->View(), *tick, NativeTask::Sight, copy, wall.target.placed);
    REQUIRE(query.only == ActorLife{});
    away.visible = true;
    CHECK_FALSE(Ask().has_value());
    Frames(5);
    REQUIRE(Ask() == true);
    REQUIRE(Distance() < 200.);
    CHECK(Distance(first) > 300.);

    // The wall script writes its shout counter and enables the draugr trigger on the host.
    ++homeWorld.globals.at(shout).value;
    host.Objects().Inputs()->Wrote({shout});
    homeWorld.At(enabler).state.flags.disabled = false;
    host.Objects().Inputs()->Changed(enabler, ObjectFlags);
    Frames(8);
    CHECK(awayWorld.globals.at(shout).value == 1.f);
    CHECK(awayWorld.globalEdits == 1);
    CHECK_FALSE(awayWorld.At(enabler).state.flags.disabled);
    CHECK_FALSE(guest.ScriptInput()->Event({box, "OnTriggerLeave"}, {}));
    const auto out = vm->Event({box, "OnTriggerLeave"}, {});
    REQUIRE(out);
    vm->Query(12, out, box, std::array{copy});
    vm->Start(12, 13);
    CHECK(vm->SamePlayer(13, copy, 0x14));
    vm->End(13);
}

TEST_CASE_METHOD(Watchers, "An NPC's death script names the killer and shakes both screens once",
                 "[scripts][death][screen][req:party/who-the-player-is:R2][req:party/each-players-own:R5]"
                 "[req:party/the-partys:R10][req:general/once:R2]")
{
    constexpr uint64_t dragon = 0xffff0001ca03;
    const auto killer = GENERATE(first, second);
    const auto form = killer == first ? 0x14U : homeActors.actors.at(second.actor).key.form;
    const auto name = GENERATE("OnDeath", "onDying");
    CHECK_FALSE(guest.ScriptInput()->Event({dragon, name}, {}));
    const bool direct = GENERATE(false, true);
    std::optional<ScriptCause> event;
    if (!direct)
    {
        event = vm->Event({dragon, name}, {});
        REQUIRE(event);
    }
    vm->Query(10, event, dragon, std::array{form}, name);
    vm->Start(10, 11);
    const auto script = vm->Native(11, dragon);
    CHECK(script.Plan({{"Game", "GetPlayer"}}).cause.line.character == killer);
    const ScreenEffect shake{.op = ScreenOp::Shake, .strength = 0.5f, .duration = 2.f};
    REQUIRE(host.ScreenInput()->Post({script.Plan({{"Game", "ShakeCamera"}}).cause, dragon}, shake));
    vm->End(11);
    Frames(8);
    CHECK(homeScreen.played == std::vector{shake});
    CHECK(awayScreen.played == std::vector{shake});
}

TEST_CASE_METHOD(Watchers, "Each dragon's absorb plays on both screens when the second killer is the guest",
                 "[scripts][death][screen][dragonborn][req:party/who-the-player-is:R2]"
                 "[req:party/the-partys:R10][req:general/once:R2]")
{
    // MQKillDragonScript.DeathSequence applies DragonPowerAbsorbISM each time. It never calls Remove.
    constexpr uint64_t quest = 0xffff00035d56;
    const ScreenEffect absorb{.op = ScreenOp::Image, .form = 0x280be, .strength = 1.f};
    const auto copy = homeActors.actors.at(second.actor).key.form;
    uint64_t dragon = 0xffffff001234;
    std::vector<ScreenEffect> expected;
    for (const auto killer : {0x14U, copy})
    {
        const auto death = vm->Event({dragon, "OnDeath"}, {});
        REQUIRE(death);
        vm->Query(10, death, dragon, std::array{killer}, "OnDeath");
        vm->Start(10, 11);
        const auto sequence = vm->Native(11, quest);
        CHECK(sequence.Plan({{"Game", "GetPlayer"}}).cause.line.character == (killer == copy ? second : first));
        REQUIRE(host.ScreenInput()->Post({sequence.cause, quest}, absorb));
        vm->End(11);
        Frames(8);
        expected.push_back(absorb);
        CHECK(homeScreen.played == expected);
        CHECK(awayScreen.played == expected);
        ++dragon;
    }
}

TEST_CASE_METHOD(Watchers, "The two ends of the absorb reach each game's player and its copy of the other actor",
                 "[world][visual][dragonborn][cutscene][req:general/same-on-every-game:R2][req:party/the-partys:R10]")
{
    constexpr uint32_t form = 0x1ca03;
    constexpr ActorLife dragon{SubjectId{form}, LifeId{1}};
    homeActors.population = std::vector<NpcObservation>{{form, 11, Dressed({})}};
    Frames(12);
    REQUIRE(awayActors.actors.contains(dragon.actor));
    homeWorld.anchors[11] = {form, true};
    const auto player = GENERATE(first, second);
    const uint32_t killerForm = player == first ? 0x14 : homeActors.actors.at(second.actor).key.form;
    constexpr uint64_t dragonHandle = 0xffff00000000ULL | form;
    const auto death = vm->Event({dragonHandle, "OnDeath"}, {});
    REQUIRE(death);
    vm->Query(10, death, dragonHandle, std::array{killerForm}, "OnDeath");
    vm->Start(10, 11);
    const auto script = vm->Native(11, dragonHandle);
    const auto killer = script.Plan({{"Game", "GetPlayer"}}).cause.line.character;
    REQUIRE(killer == player);
    const auto soul =
        script.PlanAward({killerForm}, {.kind = Award::ModActorValue, .amount = 1.f, .name = "DragonSouls"}).grant;
    REQUIRE(soul);
    CHECK(soul->only == PlayerId{});
    vm->End(11);
    homeWorld.anchors[12] = killer == first ? VisualAnchor{0x14, true} : VisualAnchor{killerForm, true, second};
    const auto input = host.Objects().Inputs();
    const VisualCue skin{.target = 11, .viewer = killer, .subgraph = "SkinFadeOut"};
    guest.Objects().Inputs()->Visual(skin);
    CHECK(guest.Objects().Inputs()->Drain().empty());
    input->Visual(skin);
    input->Visual({.target = 11, .facing = 12, .form = 0x111, .lifetime = 8.f, .viewer = killer});
    input->Visual({.target = 12, .facing = 11, .form = 0x112, .lifetime = 8.f, .viewer = killer});
    Frames(12);
    REQUIRE(awayWorld.draws.size() == 3);
    CHECK(awayWorld.draws[0].subgraph == "SkinFadeOut");
    CHECK(awayWorld.targets[0].copy == dragon);
    CHECK(awayWorld.targets[1].copy == dragon);
    CHECK(awayWorld.facing[1].player);
    CHECK(awayWorld.targets[2].player);
    CHECK(awayWorld.targets[2].copy == ActorLife{});
    CHECK(awayWorld.facing[2].copy == dragon);
    CHECK(homeWorld.draws.empty());
}

TEST_CASE_METHOD(Watchers, "An unanswered camera releases both the Papyrus stack and the save boundary",
                 "[questions][sight][save-sync][req:party/who-the-player-is:R3]")
{
    REQUIRE(host.SavingRecords());
    away.visible = true;
    REQUIRE_FALSE(Ask().has_value());
    constexpr WaitingStack stack{29, 1, 12};
    REQUIRE(vm->sight.Wait(stack, wall) == ScriptPost::Queued);
    CHECK_FALSE(host.SavingRecords());
    Frames(36, true);
    CHECK(home.returns.empty());
    Frames(6, true);
    REQUIRE(home.returns.size() == 1);
    CHECK(home.returns.front() == std::pair{stack, false});
    CHECK_FALSE(vm->sight.Waiting());
    CHECK(host.SavingRecords());
    CHECK_FALSE(Ask().has_value()); // The stack's deadline is not a camera reading.
    Frames(4); // A delayed reply can answer the next read without resuming the old call twice.
    CHECK(Ask() == true);
    CHECK(home.returns.size() == 1);
    for (int i = 0; i < 22; ++i)
    {
        static_cast<void>(Ask());
        Frames(4);
    }
    CHECK(Ask() == true);
    CHECK(home.returns.size() == 1);
}

TEST_CASE_METHOD(TravelGames, "A loading guest cannot hold sight open across a door or answer with the old camera",
                 "[questions][sight][travel][req:party/who-the-player-is:R3]")
{
    const auto vm = host.ScriptInput();
    const auto ask = [&] { return vm->sight.Read(*vm->View(), {wall.target, second}, false); };
    away.scripts.visible = true;
    REQUIRE_FALSE(ask().has_value());
    Frames(5);
    REQUIRE(ask() == true);
    away.native.loading = true;
    home.native.queue = QueuedMove{road, 0, true};
    Frames(12);
    REQUIRE(away.native.queue);
    CHECK(ask() == false); // Host knows the departure even if the other game is still sending reports.
    CHECK_FALSE(vm->sight.Waiting());
    away.native.loading = false;
    Frames(16);
    Together(road);
    REQUIRE_FALSE(ask().has_value());
    Frames(5);
    CHECK(ask() == true);
}

TEST_CASE_METHOD(Watchers, "A guard's timer measures the nearest player and sees either, a personal deed does neither",
                 "[questions][req:party/who-the-player-is:R3]")
{
    constexpr uint32_t guardForm = 0x253;
    const ScriptCause deed{world, {{}, {}, ana, first}};
    vm->Registered(trigger, RegistrationFor("RegisterForSingleUpdate"), deed);
    const auto tick = vm->Event({trigger, "OnUpdate"}, {});
    REQUIRE(tick);
    const auto view = vm->View();
    for (const auto task : {NativeTask::Distance, NativeTask::Sight})
    {
        const auto own = ScriptQuestion::Ask(*view, deed, task, guardForm, 0x14);
        CHECK(own.test == SpatialTest::None); // Original on the host's own body.
        const auto all = ScriptQuestion::Ask(*view, *tick, task, guardForm, 0x14);
        REQUIRE_FALSE(all.subject);
        REQUIRE(all.test == (task == NativeTask::Distance ? SpatialTest::Distance : SpatialTest::Sight));
        SpatialAnswer answer(all.test), local(all.test);
        for (const auto& member : view->party)
        {
            const bool nearby = member.copy && member.copy == homeActors.actors.at(second.actor).key;
            const auto value = task == NativeTask::Distance ? (nearby ? 10. : 1900.) : (nearby ? 1. : 0.);
            if (SpatialQuestion::Includes(member, all.only))
                answer.Include(value);
            if (member.body == first)
                local.Include(value);
        }
        CHECK(answer.value == (task == NativeTask::Distance ? 10. : 1.));
        CHECK(local.value == (task == NativeTask::Distance ? 1900. : 0.));
    }
}

TEST_CASE_METHOD(Watchers, "One direct camera wait resumes yes while a guest's wall timer also counts the host",
                 "[questions][sight][req:party/who-the-player-is:R3]")
{
    const auto copy = homeActors.actors.at(second.actor).key.form;
    const ScriptCause deed{world, {{}, {}, ben, second}};
    const auto view = vm->View();
    const auto direct = ScriptQuestion::Ask(*view, deed, NativeTask::Sight, copy, wall.target.placed);
    const SightQuestion guestOnly{wall.target, direct.only};
    REQUIRE(direct.only == second);
    away.visible = true;
    REQUIRE_FALSE(vm->sight.Read(*view, guestOnly, false).has_value());
    constexpr WaitingStack stack{52, 17, 12};
    REQUIRE(vm->sight.Wait(stack, guestOnly) == ScriptPost::Queued);
    Frames(4, true);
    CHECK(home.returns.empty());
    Frames(5);
    REQUIRE(home.returns == std::vector{std::pair{stack, true}});
    vm->Registered(trigger, RegistrationFor("RegisterForSingleUpdate"), deed);
    const auto tick = vm->Event({trigger, "OnUpdate"}, {});
    REQUIRE(tick);
    away.visible = false;
    Frames(10);
    REQUIRE(vm->sight.Read(*view, guestOnly, true) == false);
    const auto shared = ScriptQuestion::Ask(*view, *tick, NativeTask::Sight, copy, wall.target.placed);
    REQUIRE(shared.only == ActorLife{});
    CHECK(vm->sight.Read(*view, {wall.target, shared.only}, true) == true);
    CHECK(ScriptQuestion::Ask(*view, deed, NativeTask::Distance, copy, wall.target.placed).test == SpatialTest::None);
    const auto distance = ScriptQuestion::Ask(*view, *tick, NativeTask::Distance, copy, wall.target.placed);
    REQUIRE(distance.test == SpatialTest::Distance);
    SpatialAnswer nearest(distance.test);
    for (const auto& member : view->party)
        if (SpatialQuestion::Includes(member, distance.only))
            nearest.Include(member.body == second ? 5000. : 300.);
    CHECK(nearest.value == 300.);
    CHECK(home.returns.size() == 1);
}
