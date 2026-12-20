#include <bit>
#include <array>
#include <catch2/catch.hpp>
#include <map>
#include <memory>
#include <scenes/rules/Screen.h>
#include <scripts/DirectTypes.h>
#include <scripts/ScriptCallbacks.h>
#include <scripts/rules/Body.h>
#include <core/rules/NpcSubject.h>
#include <scripts/rules/Invocation.h>
#include <scripts/rules/Orders.h>
#include <scripts/rules/Placement.h>
#include <string>

using namespace Coop;

namespace
{
constexpr WorldId world{7};
constexpr PlayerId host{1}, guest{2};
constexpr ActorLife first{SubjectId{10}, LifeId{1}}, second{SubjectId{20}, LifeId{2}}, npc{SubjectId{30}, LifeId{1}};
constexpr uint32_t copy = 0xff001234;
constexpr uint64_t lever = 0xffff00000042;
NativePlan PlanNative(const ScriptView& aView, ScriptCause aCause, NativeCall aCall, PlayerId aSeller = {})
{
    return ScriptInvocation{std::make_shared<const ScriptView>(aView), aCause, aSeller}.Plan(aCall);
}

ScriptView Party()
{
    ScriptView view{world, host, host};
    view.party = {{host, first}, {guest, second, ActorKey{world, second, copy}}};
    const auto amounts = std::make_shared<ScriptBalances>();
    amounts->gold = 11;
    amounts->bags[guest] = {{kGold, 5}, {ItemId{26}, 4}};
    view.balances = amounts;
    return view;
}
} // namespace

TEST_CASE("A script looks up the exact party member before checking life and travel", "[scripts]")
{
    auto view = Party();
    auto& sender = view.party.back();
    sender.alive = false;
    sender.travelling = true;
    CHECK(view.Member(guest) == &sender);
    CHECK(view.Member(host) == &view.party.front());
    view.party.pop_back();
    CHECK_FALSE(view.Member(guest));
}

TEST_CASE("Only a stage received in transit waits for the same living player to arrive",
          "[scripts][system-quests][travel]")
{
    auto view = Party();
    const ScriptAction order{ScriptOp::Stage, guest, second};
    auto& sender = view.party.back();
    sender.travelling = true;
    CHECK(DecideStageDelivery(view, order, false) == StageDelivery::Apply);
    CHECK(DecideStageDelivery(view, order, true) == StageDelivery::Wait);
    sender.travelling = false;
    CHECK(DecideStageDelivery(view, order, true) == StageDelivery::Apply);
    sender.alive = false;
    CHECK(DecideStageDelivery(view, order, true) == StageDelivery::Discard);
    sender.alive = true;
    sender.body.life = LifeId{3};
    CHECK(DecideStageDelivery(view, order, true) == StageDelivery::Discard);
    view.party.pop_back();
    CHECK(DecideStageDelivery(view, order, true) == StageDelivery::Discard);
}

TEST_CASE("The guest copy pulling the lever is PlayerRef only inside its invocation",
          "[scripts][req:party/who-the-player-is:R1][req:party/who-the-player-is:R2]")
{
    ScriptCallbacks vm(Party());
    const auto event = vm.Event({lever, "OnActivate"}, {});
    REQUIRE(event);
    vm.Query(1, event, lever, std::array{copy});
    vm.Query(2, event, lever, std::array{0x14U});
    vm.Start(2, 21);
    vm.Start(1, 11);
    CHECK(vm.SamePlayer(11, copy, 0x14));
    CHECK(vm.SamePlayer(11, 0x14, copy));
    CHECK_FALSE(vm.SamePlayer(11, 0x14, copy + 1));
    CHECK_FALSE(vm.SamePlayer(21, 0x14, copy));
    const auto read = vm.Native(11, lever).Plan({{"Game", "getplayer"}});
    CHECK(read.task == NativeTask::Player);
    CHECK(read.cause.line.character == second);
    CHECK_FALSE(read.cause.personal);
    CHECK(vm.Native(21, lever).Plan({{"Game", "GetPlayer"}}).cause.line.character == first);
    const auto stage = vm.Native(11, lever).Plan({{"Quest", "SetCurrentStageID"}});
    vm.Query(3, stage.cause, 77, {});
    vm.End(11);
    vm.Start(3, 31);
    CHECK(vm.SamePlayer(31, copy, 0x14));
    vm.Query(3, {}, lever, {});
    vm.Start(3, 11);
    CHECK_FALSE(vm.SamePlayer(11, copy, 0x14));
    auto next = Party();
    next.party.back().body.life = LifeId{3};
    next.party.back().copy = ActorKey{world, next.party.back().body, copy + 1};
    vm.Publish(next);
    CHECK_FALSE(vm.SamePlayer(31, copy, 0x14));
    CHECK(vm.SamePlayer(31, copy + 1, 0x14));
    CHECK(vm.Native(31, lever).Plan({{"Game", "GetPlayer"}}).cause.line.character == next.party.back().body);
}

TEST_CASE("Discarding a query removes only work which has not yet reached its stack",
          "[scripts][req:party/who-the-player-is:R2]")
{
    ScriptCallbacks vm(Party());
    vm.Query(10, {}, lever, std::array{copy});
    vm.Discard(10);
    vm.Start(10, 100);
    CHECK_FALSE(vm.Stack(100));
    vm.Query(10, {}, lever, std::array{copy});
    vm.Start(10, 100);
    vm.Discard(10);
    CHECK(vm.SamePlayer(100, copy, 0x14));
    vm.End(100);
    CHECK_FALSE(vm.Stack(100));
    vm.Query(10, {}, lever, std::array{copy});
    vm.Query(10, {}, lever, {}); // The VM reused the query address before it started.
    vm.Start(10, 100);
    CHECK_FALSE(vm.SamePlayer(100, copy, 0x14));
}

TEST_CASE("Re-queuing a running stack from a tasklet keeps its guest cause and seller",
          "[scripts][req:party/who-the-player-is:R2]")
{
    ScriptCallbacks vm(Party());
    const ScriptCause picked{world, {{}, npc, guest, second}};
    vm.Query(10, picked, lever, {});
    vm.Start(10, 100);
    vm.RememberSeller(100, guest);

    // ProcessCall (104853) re-queues a running stack through 104848 with CodeTasklet* (never in 104943)
    // or with the already-consumed RawFuncCallQuery* when deferring a non-tasklet-safe call.
    vm.Start(999, 100);
    vm.Start(10, 100);

    const auto read = vm.Native(100, lever).Plan({{"Game", "GetPlayer"}});
    CHECK(read.remote);
    CHECK(read.cause.line.player == guest);
    CHECK(read.cause.line.character == second);
    CHECK(vm.SamePlayer(100, copy, 0x14));
    CHECK(vm.Native(100, lever).seller == guest);
    vm.End(100);
    CHECK_FALSE(vm.Stack(100));
}

TEST_CASE("A missing doer releases the world task without handing over a personal cost",
          "[scripts][req:party/who-the-player-is:R2][req:party/which-player:R3]")
{
    auto view = Party();
    const ScriptCause picked{world, {{}, npc, guest, second}};
    const ScriptCause personal{world, picked.line, -1, true};
    ScriptCallbacks vm(view);
    vm.Query(1, picked, lever, {});
    vm.Start(1, 10);
    view.party.pop_back();
    vm.Publish(view);
    const auto read = vm.Native(10, lever).Plan({{"Game", "GetPlayer"}});
    CHECK_FALSE(read.remote);
    CHECK_FALSE(read.suppress);
    CHECK(read.cause.line.player == PlayerId{});
    CHECK(Addressed(view, read.cause)->player == host);
    CHECK_FALSE(Addressed(view, personal));
    CHECK(vm.Native(10, lever).Plan({{"ObjectReference", "RemoveItem"}, 0x14, 26}).suppress);
    CHECK(vm.Native(10, lever).Plan({{"ObjectReference", "RemoveItem"}, 0x14, 15}).debit);
    vm.Removed(personal, kGold, 4);
    vm.Removed(picked, ItemId{26}, 4);
    CHECK(vm.Drain().empty());
    vm.Removed(picked, kGold, 4);
    REQUIRE(vm.Drain().size() == 1);
    view.party.front().alive = false;
    CHECK_FALSE(Addressed(view, picked));
    CHECK_FALSE(Addressed(view, ScriptCause{WorldId{8}}));
}

TEST_CASE("An NPC death shares the story while PlayerRef still means the killer",
          "[scripts][death][screen][req:party/who-the-player-is:R2][req:party/each-players-own:R5]"
          "[req:party/the-partys:R10]")
{
    const auto view = Party();
    constexpr uint64_t dragon = 0xffff0001ca03;
    for (const auto name : {"oNDeath", "ONDYING"})
    {
        const auto event = DeliverScript(view, {dragon, name}, {}, {});
        REQUIRE(event);
        for (const auto form : {copy, 0x14U})
        {
            const auto cause = Invocation(view, event, dragon, form);
            CHECK(cause.story);
            CHECK_FALSE(cause.personal);
            CHECK(cause.line.character == (form == copy ? second : first));
            CHECK(Addressed(view, cause) == ScriptPlayer(view, form));
            CHECK(ScreenAudience(cause, host) == PlayerId{});
            CHECK(BoxChooser(cause, host) == host);
        }
        const auto unclaimed = Invocation(view, event, dragon, 0);
        CHECK(unclaimed.line.player == PlayerId{});
        CHECK_FALSE(unclaimed.story);
        CHECK(ScreenAudience(unclaimed, host) == PlayerId{});
    }

    const ScriptCause deed{world, {.player = guest, .character = second}};
    const auto nested = DeliverScript(view, {dragon, "OnDeath"}, deed, {});
    REQUIRE(nested);
    CHECK(ScreenAudience(Invocation(view, nested, dragon, 0x14), host) == guest);
    const auto hit = DeliverScript(view, {dragon, "OnHit"}, {}, {});
    REQUIRE(hit);
    CHECK(ScreenAudience(Invocation(view, hit, dragon, copy), host) == guest);
}

TEST_CASE("A death on the player's body or active effect stays with that player",
          "[scripts][death][screen][req:party/each-players-own:R9][req:party/each-players-own:R8]")
{
    const auto view = Party();
    for (const uint64_t handle : {0xffff00000014ULL, 0x2001100000014ULL})
    {
        const auto event = DeliverScript(view, {handle, "OnDying"}, {}, {});
        REQUIRE(event);
        const auto cause = Invocation(view, event, handle, copy);
        CHECK(cause.personal);
        CHECK_FALSE(cause.story);
        CHECK(cause.line.character == first);
        CHECK(ScreenAudience(cause, host) == host);
    }
    CHECK_FALSE(DeliverScript(view, {0xffff00000000ULL | copy, "OnDeath"}, {}, {}));
}

TEST_CASE("A lever's one-shot timer carries its guest through a stage and the queued story fragment",
          "[scripts][req:party/who-the-player-is:R2]")
{
    ScriptCallbacks vm(Party());
    const auto pull = vm.Event({lever, "OnActivate"}, {});
    REQUIRE(pull);
    vm.Query(1, pull, lever, std::array{copy});
    vm.Start(1, 10);
    vm.Registered(lever, RegistrationFor("RegisterForSingleUpdate"), vm.Native(10, lever).cause);
    vm.End(10);

    const auto tick = vm.Event({lever, "onupdate"}, {});
    REQUIRE(tick);
    REQUIRE(tick->timer);
    vm.Query(2, tick, lever, {});
    vm.Start(2, 20);
    const auto stage = vm.Native(20, lever).Plan({{"Quest", "SetCurrentStageID"}});
    vm.Query(3, stage.cause, 77, std::array{0x14U}, "Fragment_10");
    vm.End(20);
    vm.Start(3, 30);
    const auto fragment = vm.Native(30, 77).cause;
    CHECK(fragment.story);
    CHECK(fragment.line.character == second);
    CHECK(vm.SamePlayer(30, copy, 0x14));
    const auto later = vm.Event({lever, "OnUpdate"}, {});
    REQUIRE(later);
    CHECK_FALSE(later->timer);
    CHECK(later->line.player == PlayerId{});
}

TEST_CASE("Timers replace the registration of that clock and delayed casts outlive their stack",
          "[scripts][req:party/who-the-player-is:R2]")
{
    ScriptCallbacks vm(Party());
    const ScriptCause picked{world, {ActionId{7}, npc, guest, second, 2, 3, 4, 5}, 1};
    const ScriptCause other{world, {ActionId{8}, npc, host, first}};
    vm.Registered(lever, NativeKind{"Form", "RegisterForUpdate"}.timer, picked);
    vm.Registered(lever, NativeKind{"Form", "RegisterForSingleUpdateGameTime"}.timer, picked);
    vm.Registered(lever, NativeKind{"Form", "registerforsingleupdate"}.timer, other);
    const auto tick = vm.Event({lever, "OnUpdate"}, {});
    REQUIRE(tick);
    CHECK(tick->line.player == host);
    CHECK(tick->timer);
    CHECK_FALSE(vm.Event({lever, "OnUpdate"}, {})->timer);
    CHECK(RegistrationFor("RegisterForSingleUpdat").action == Registration::None);
    const auto unrelated = vm.Event({lever + 1, "OnUpdateGameTime"}, {});
    REQUIRE(unrelated);
    CHECK_FALSE(unrelated->timer);
    const auto game = vm.Event({lever, "ONUPDATEGAMETIME"}, {});
    REQUIRE(game);
    CHECK(game->line.info == 3);
    CHECK(game->stage == 1);
    vm.Registered(lever, NativeKind{"Form", "RegisterForUpdate"}.timer, picked);
    CHECK(vm.Event({lever, "OnUpdate"}, {})->timer);
    CHECK(vm.Event({lever, "OnUpdate"}, {})->timer);
    vm.Registered(lever, NativeKind{"Form", "UnregisterForUpdate"}.timer, other);
    CHECK_FALSE(vm.Event({lever, "OnUpdate"}, {})->timer);
    vm.Queue(99, DelayedScript{7, picked});
    vm.Queue(100, DelayedScript{8, other});
    CHECK_FALSE(vm.Run(100, 7));
    CHECK_FALSE(vm.Run(100, 8));
    const auto cast = vm.Run(99, 7);
    REQUIRE(cast);
    CHECK(cast->cause.line.character == second);
    CHECK_FALSE(vm.Run(99, 7));
    vm.Queue(99, DelayedScript{7, picked});
    vm.Queue(99, {}); // Skyrim refused the queue request.
    CHECK_FALSE(vm.Run(99, 7));
}

TEST_CASE("A directed spell keeps its doer or chooses the nearest comparable living player at the cast",
          "[scripts][req:party/which-player:R1][req:party/which-player:R3][req:party/who-the-player-is:R3]")
{
    auto view = Party();
    const std::array ranges{ScriptRange{host, 900.f}, ScriptRange{guest, 100.f}};
    const ScriptCause worldAct{world};
    const ScriptCause pulled{world, {{}, npc, host, first}};
    CHECK(view.Directed(pulled, ranges)->player == host);
    CHECK(view.Directed(worldAct, ranges)->player == guest);
    view.party.front().travelling = true;
    CHECK(view.Directed(pulled, ranges)->player == host); // Travel does not transfer the original player's deed.
    CHECK(view.Directed(worldAct, ranges)->player == guest);
    view.party.front().travelling = false;
    const std::array withoutOrigin{ScriptRange{host}, ScriptRange{guest}};
    CHECK_FALSE(view.Directed(worldAct, {}));
    CHECK(view.Directed(worldAct, withoutOrigin)->player == host);
    const std::array onlyGuest{ScriptRange{guest}};
    CHECK(view.Directed(pulled, onlyGuest)->player == guest);
    CHECK_FALSE(view.Directed({world, pulled.line, -1, true}, onlyGuest));
    view.party.front().alive = false;
    CHECK(view.Directed(worldAct, withoutOrigin)->player == guest);
    CHECK(view.Directed(pulled, ranges)->player == guest);
    CHECK_FALSE(view.Directed({world, pulled.line, -1, true}, ranges));
    view.party.back().alive = false;
    CHECK_FALSE(view.Directed(worldAct, ranges));
    view.party.back().alive = true;
    view.party.erase(view.party.begin());
    CHECK(view.Directed(pulled, ranges)->player == guest);
    NativeCall cast{{"Spell", "Cast"}};
    CHECK(cast.kind.target == 1);
    cast.target = 0x14;
    CHECK(PlanNative(view, pulled, cast).targetPlayer);
    cast.kind = {"Spell", "RemoteCast"};
    CHECK(cast.kind.target == 2);
    cast.target = 0x45;
    CHECK_FALSE(PlanNative(view, pulled, cast).targetPlayer);
}

TEST_CASE("A plugin can message an alias, but an engine alias is not proof that the quest is personal",
          "[scripts][req:party/each-players-own:R9]")
{
    constexpr uint64_t alias = 0x000000050003372b;
    CHECK_FALSE(ScriptEvent::Plugin(0, 100, 200));
    CHECK_FALSE(ScriptEvent::Plugin(100, 100, 200));
    CHECK_FALSE(ScriptEvent::Plugin(199, 100, 200));
    CHECK(ScriptEvent::Plugin(200, 100, 200));
    CHECK(ScriptEvent::Plugin(99, 100, 200));
    auto view = Party();
    const ScriptCause picked{world, {{}, npc, guest, second}};
    const auto relay = DeliverScript(view, {alias, "OnItemAdded", true}, picked, {});
    REQUIRE(relay);
    CHECK(relay->line.player == guest);
    CHECK_FALSE(relay->personal);
    view.local = guest;
    ScriptCallbacks vm(view);
    CHECK(vm.Event({alias, "OnMenuOpen", true}, {})->personal);
    CHECK(vm.Event({alias, "OnPlayerLoadGame"}, {})->personal);
    CHECK_FALSE(vm.Event({alias, "OnItemAdded"}, {}));
    CHECK_FALSE(vm.Event({alias, "OnLocationChange"}, {}));
    CHECK_FALSE(vm.Event({alias, "OnObjectEquipped"}, {}));
}

TEST_CASE("A guest delivers personal effects and startup without running the world's activation",
          "[scripts][req:party/each-players-own:R9]")
{
    auto view = Party();
    view.local = guest;
    view.party.back().copy.reset();
    ScriptCallbacks vm(view);
    CHECK_FALSE(vm.Event({lever, "OnActivate"}, {}));
    CHECK_FALSE(vm.Event({0x0000000500000014, "OnHit"}, {})); // Alias 5, not PlayerRef.
    CHECK_FALSE(vm.Event({0x2001200000042, "OnEffectStart"}, {}));
    const auto death = vm.Event({0xffff00000014, "OnDeath"}, {});
    REQUIRE(death);
    CHECK(death->personal);
    CHECK(death->line.character == second);
    CHECK_FALSE(vm.Native(100, lever).Plan({{"Utility", "Wait"}}).suppress);
    CHECK(vm.Native(100, lever).Plan({{"Quest", "SetCurrentStageID"}}).suppress);
    const auto effect = vm.Event({0x2001200000014, "OnEffectStart"}, {});
    REQUIRE(effect);
    CHECK(effect->line.player == guest);
    CHECK(effect->personal);
    CHECK(vm.Event({lever, "OnPlayerLoadGame"}, {})->personal);
    CHECK(vm.Event({lever, "OnKeyDown", true}, {})->personal);
    vm.Registered(lever, NativeKind{"Form", "RegisterForUpdate"}.timer, *effect);
    CHECK(vm.Event({lever, "OnUpdate"}, {})->personal);
    CHECK_FALSE(vm.Event({lever, "OnUpdateGameTime"}, {}));
}

TEST_CASE("A guest inventory request observes the same teammate requirement as the host",
          "[scripts][req:features/followers:E6]")
{
    const auto view = Party();
    const ScriptCause cause{world, {ActionId{7}, npc, guest, second}};
    NativeCall open{{"Actor", "OpenInventory"}, 99};
    open.teammate = GENERATE(false, true);
    open.forceInventory = GENERATE(false, true);
    const auto plan = PlanNative(view, cause, open);
    const bool allowed = open.teammate || open.forceInventory;
    CHECK(plan.open == allowed);
    CHECK(plan.suppress == !allowed);

    const auto local = PlanNative(view, {world}, open);
    CHECK_FALSE(local.open);
    CHECK_FALSE(local.suppress); // Skyrim checks the host's own call.
}

TEST_CASE("Only the story asks the whole party for gold, the addressee keeps personal goods and skills",
          "[scripts][req:party/party-payment:R3][req:party/party-payment:R4]")
{
    const auto view = Party();
    ScriptCause cause{world, {ActionId{7}, npc, guest, second}};
    const auto query = [&](NativeCall call) { return PlanNative(view, cause, call); };
    CHECK(query({{"Actor", "GetGoldAmount"}, copy}).answer == 11);
    CHECK(query({{"ObjectReference", "GetItemCount"}, 0x14, 15}).answer == 11);
    CHECK(query({{"ObjectReference", "GetItemCount"}, copy, 26}).answer == 4);
    CHECK_FALSE(query({{"ObjectReference", "GetItemCount"}, 99, 15}).answer);
    const auto gift = query({{"Actor", "ShowGiftMenu"}, 99});
    CHECK(gift.remote);
    CHECK_FALSE(gift.open);
    CHECK_FALSE(gift.answer); // The value is known only after the picker closes the menu.
    // The VM substitutes the live actor. Skyrim reads the actor's actual value, including boosts.
    for (const auto* name : {"GetLevel", "HasPerk", "GetActorValue", "GetBaseActorValue"})
    {
        const auto read = query({{"Actor", name}, 0x14});
        CHECK(read.remote);
        CHECK_FALSE(read.suppress);
        CHECK_FALSE(read.answer);
        CHECK(read.task == NativeTask::Other);
    }
    CHECK(query({{"Faction", "CanPayCrimeGold"}, 999}).task == NativeTask::FineCheck);
    CHECK(DirectTest::CanPay(view, 11));
    CHECK_FALSE(DirectTest::CanPay(view, 12));
    CHECK(query({{"ObjectReference", "RemoveItem"}, 0x14, 15}).debit);
    CHECK_FALSE(query({{"ObjectReference", "RemoveItem"}, 0x14, 15, 0x1a001}).debit);
    cause.personal = true;
    CHECK(query({{"ObjectReference", "GetItemCount"}, copy, 15}).answer == 5);
    CHECK_FALSE(query({{"Quest", "SetCurrentStageID"}}).cause.personal);
    cause = ScriptCause{world};
    const auto local = ScriptInvocation{std::make_shared<const ScriptView>(view), cause}.Plan(
        {{"Actor", "ShowGiftMenu"}, 99}, std::array{ScriptRange{host}, ScriptRange{guest}});
    CHECK_FALSE(local.answer);
    CHECK_FALSE(local.suppress);
    CHECK(local.cause.line.player == host);
    CHECK(local.cause.line.character == first);
    CHECK(query({{"Actor", "GetGoldAmount"}, 0x14}).answer == 11);
}

TEST_CASE("A gift without a deed picks the nearest available player and never redirects an owned line",
          "[scripts][gift-menu][req:party/which-player:R3][req:party/who-the-player-is:R3]")
{
    const auto view = std::make_shared<ScriptView>(Party());
    constexpr PlayerId third{3};
    const ActorLife visitor{SubjectId{31}, LifeId{3}};
    view->party.push_back({third, visitor});
    const std::array ranges{ScriptRange{host, 900.f}, ScriptRange{guest, 100.f}, ScriptRange{third, 400.f}};
    const NativeCall gift{{"Actor", "ShowGiftMenu"}, 99};
    const ScriptInvocation story{view, {world}};
    CHECK(story.Plan(gift, ranges).cause.line.player == guest);
    const ScriptInvocation owned{view, {world, {ActionId{7}, npc, host, first}}};
    CHECK(owned.Plan(gift, ranges).cause.line.player == host);
    view->party.front().alive = false;
    CHECK(story.Plan(gift, ranges).cause.line.player == guest);
    CHECK(owned.Plan(gift, ranges).suppress);
    view->party[1].travelling = true;
    const auto chosen = story.Plan(gift, ranges);
    CHECK_FALSE(chosen.suppress);
    CHECK(chosen.cause.line.player == third);
    CHECK(chosen.cause.line.character == visitor);
    view->party.back().alive = false;
    CHECK(story.Plan(gift, ranges).suppress);
}

TEST_CASE("Direct conditions keep the NPC and read the named player before applying Skyrim's comparison",
          "[scripts][req:features/dialogue:R3][req:party/party-payment:R3]")
{
    const auto view = Party();
    const ScriptCause cause{world, {ActionId{7}, npc, guest, second}};
    const auto race = DirectTest{130}.Judge(view, cause);
    CHECK(race.runOnCharacter);
    CHECK(race.function == 69);
    CHECK(DirectTest{72, false, true, true}.Judge(view, cause).value == 1.f);
    CHECK_FALSE(DirectTest{72, false, false, true}.Judge(view, cause).value);
    CHECK_FALSE(DirectTest{72, false, true, false}.Judge(view, cause).value);
    CHECK(DirectTest{47, true, false, false, 15}.Judge(view, cause).value == 11.f);
    CHECK(DirectTest{48, false, true}.Judge(view, cause).value == 11.f);
    CHECK_FALSE(DirectTest{48}.Judge(view, cause).value);
    for (const uint16_t function : std::array<uint16_t, 4>{14, 277, 448, 80})
    {
        const auto read = DirectTest{function, true}.Judge(view, cause);
        CHECK(read.runOnCharacter);
        CHECK_FALSE(read.value);
        CHECK(read.function == function);
    }
    CHECK(DirectTest::Passes(11.f, 3, 11.f));
    CHECK_FALSE(DirectTest::Passes(11.f, 2, 11.f));
    CHECK(DirectTest::Passes(0.f, 1, 1.f));
    const SpeechCheck speech{50.f, 10.f, 25.f, 5.f};
    CHECK(speech.Strength(1.f) == Approx(12.5f));
    CHECK(speech.Bribe(1.f, 1.f, 2.f, 1.f, 1.f, 1.f) == Approx(190.f));
    CHECK(SpeechCheck::Cost(11.9f) == 11);

    const SpeechCheck picker{50.f, 10.f, 30.f, 5.f};
    CHECK(picker.Strength(2.f) == Approx(14.4f));
    CHECK(picker.Bribe(1.f, 0.5f, 2.f, 0.1f, 1.f, 2.f) == Approx(84.f));
    CHECK(SpeechCheck{0.f, 10.f, 150.f, 5.f}.Strength(2.f) == 0.f);
}

TEST_CASE("Only the host VM orders a script action for a matching life",
          "[scripts][req:party/party-payment:R4][req:features/dialogue:R5]")
{
    const ActorFacts player{second, guest, true, true}, target{npc, host, false, true};
    ScriptAction request{ScriptOp::Price, guest, second, {}, kGold, 22};
    CHECK_FALSE(DecideScriptOrder(host, guest, request, player, target).charge);
    CHECK(DecideScriptOrder(host, host, request, player, target).charge == Operation::WorldScript);
    request = {ScriptOp::Training, guest, second, npc};
    CHECK_FALSE(DecideScriptOrder(host, guest, request, player, target).menu);
    CHECK(DecideScriptOrder(host, host, request, player, target).menu == ScriptMenu{ScriptOp::Training, second, npc});
    request.target.life = LifeId{3};
    CHECK_FALSE(DecideScriptOrder(host, host, request, player, target).menu);
    const ActorFacts back{{second.actor, LifeId{9}}, guest, true, true};
    request = {ScriptOp::Price, guest, second, {}, kGold, 5};
    CHECK(DecideScriptOrder(host, host, request, back, {}).charge == Operation::WorldScript);
    CHECK(DecideScriptOrder(host, host, request, {}, {}).charge == Operation::WorldScript);
    request.item = ItemId{26};
    CHECK(DecideScriptOrder(host, host, request, player, {}).charge == Operation::Personal);
    CHECK_FALSE(DecideScriptOrder(host, host, request, back, {}).charge);
    request.watch = {501, 0};
    CHECK(DecideScriptOrder(host, host, request, {}, {}).charge == Operation::WorldScript);
    request.operation = ScriptOp::Personal;
    CHECK_FALSE(DecideScriptOrder(host, host, request, back, {}).charge);
    CHECK_FALSE(DecideScriptOrder(host, host, request, {}, {}).charge);
}

TEST_CASE("A departed picker leaves the party charge but no personal operations",
          "[scripts][req:party/party-payment:R5][req:party/who-the-player-is:R2]")
{
    auto view = Party();
    view.party.pop_back();
    const ScriptCause picked{world, {{}, npc, guest, second}};
    const ScriptInvocation line{std::make_shared<const ScriptView>(view), picked};
    REQUIRE(line.cause.departed);
    CHECK(line.Plan({{"Game", "IncrementStat"}}).suppress);
    CHECK(line.Plan({{"Actor", "ShowBarterMenu"}, 0x13486}).suppress);
    CHECK(line.Plan({{"ObjectReference", "AddItem"}, 0x14, 26}).suppress);
    NativeCall remove{{"ObjectReference", "RemoveItem"}, 0x14, 26};
    CHECK(line.Plan(remove).suppress);
    remove.watch = {500, 0};
    CHECK_FALSE(line.Plan(remove).suppress);
    CHECK(line.Plan(remove).debit);
    remove.destination = 0x13486;
    CHECK(line.Plan(remove).suppress);
    remove = {{"ObjectReference", "RemoveItem"}, 0x14, static_cast<uint32_t>(kGold)};
    CHECK_FALSE(line.Plan(remove).suppress);
    CHECK(line.Plan(remove).debit);
    remove.self = 0x13486;
    CHECK_FALSE(line.Plan(remove).debit);
    CHECK_FALSE(line.Plan(remove).suppress);
}

TEST_CASE("A departed picker keeps the origin of a child query, sale and story grant distinct",
          "[departed-deed][scripts][req:party/the-partys:R5][req:party/each-players-own:R4]")
{
    auto view = Party();
    view.party.pop_back();
    const ScriptCause picked{world, {{}, npc, guest, second}};
    const auto gone = CurrentDeed(view, picked);
    const auto child = Invocation(view, gone, lever, 0x14);
    CHECK(child.departed);
    CHECK(child.line.player == PlayerId{});
    const auto sell = PlanNative(view, gone, {{"ObjectReference", "RemoveItem"}, 0x14, 26});
    CHECK(sell.suppress);
    CHECK(sell.nextSeller == guest);
    NativeCall pay{{"ObjectReference", "AddItem"}, 0x14, 15};
    pay.origin = RewardSource{.self = 0x14, .questFragment = true};
    const auto sale = PlanNative(view, gone, pay, guest);
    CHECK(sale.suppress);
    CHECK_FALSE(sale.items);
    CHECK(sale.nextSeller == PlayerId{});
    const auto reward = PlanNative(view, gone, pay);
    REQUIRE(reward.items);
    CHECK(reward.items->operation == ScriptOp::Gift);
    CHECK_FALSE(reward.suppress);
    pay.origin->equipment = true;
    CHECK(PlanNative(view, gone, pay).suppress);
    NativeCall dress{{"Actor", "EquipItem"}, 0x14, 0xcee80};
    dress.kind.task = NativeTask::Dress;
    dress.origin = RewardSource{.self = 0x14, .questFragment = true};
    const auto outfit = PlanNative(view, gone, dress);
    REQUIRE(outfit.items);
    CHECK(outfit.items->operation == ScriptOp::Dress);
    dress.preventRemoval = true;
    CHECK(PlanNative(view, gone, dress).suppress);
}

TEST_CASE("A guest reference carried across a wait keeps only its proven party operations",
          "[departed-deed][script-items][req:party/the-partys:R2][req:party/the-partys:R5]")
{
    auto view = Party();
    const auto picked = Invocation(view, ScriptCause{world, {{}, npc, guest, second}}, lever, 0);
    view.party.pop_back();
    const ScriptInvocation line{std::make_shared<const ScriptView>(view), picked};
    const StoryReward reward{.kind = Award::AdvanceSkill, .amount = 10, .name = "Speechcraft"};
    const RewardSource story{.self = copy, .questFragment = true};
    const auto award = line.PlanAward(story, reward);
    REQUIRE(award.grant);
    CHECK(award.grant->only == PlayerId{});
    CHECK_FALSE(line.PlanAward({.self = copy, .script = "FavorDialogueScript", .function = "Persuade"}, reward)
                    .runNative);
    NativeCall gift{{"ObjectReference", "AddItem"}, copy, 15};
    gift.origin = story;
    const auto shared = line.Plan(gift);
    REQUIRE(shared.items);
    CHECK(shared.items->operation == ScriptOp::Gift);
    CHECK_FALSE(shared.remote);
    CHECK(shared.itemPlayer == copy);
    CHECK(PlanNative(view, picked, gift, guest).suppress);
    CHECK(line.Plan({{"ObjectReference", "GetItemCount"}, copy, 15}).answer == 11);
    const auto price = line.Plan({{"ObjectReference", "RemoveItem"}, copy, 15});
    CHECK(price.debit);
    CHECK(price.itemPlayer == copy);
    CHECK(line.Plan({{"ObjectReference", "RemoveItem"}, copy, 26}).suppress);
    NativeCall move{{"ObjectReference", "RemoveItem"}, 0x13486, 26};
    move.destination = copy;
    CHECK(line.Plan(move).suppress);
    gift.self = 0x13486;
    CHECK_FALSE(line.Plan(gift).suppress);
    CHECK_FALSE(line.Plan(gift).items);
    gift.self = copy;
    view.targets[copy] = npc;
    const ScriptInvocation replaced{std::make_shared<const ScriptView>(view), picked};
    CHECK_FALSE(replaced.PlanAward(story, reward).grant);
    CHECK_FALSE(replaced.Plan(gift).items);
    CHECK_FALSE(replaced.Plan({{"ObjectReference", "RemoveItem"}, copy, 15}).debit);
}

TEST_CASE("Only a host story job can outlive its addressee, never its world or resolved destination",
          "[departed-deed][script-items][req:party/the-partys:R4]")
{
    auto view = Party();
    view.party.pop_back();
    ScriptAction gift{ScriptOp::Gift, guest, second, {}, kGold, 40};
    DelayedScript job{72, {world}, false, {}, false, gift};
    const ScriptItemRun retired{kGold, 40, {}, 0};
    CHECK(CompletedItem(view, job, retired) == gift);
    CHECK_FALSE(CompletedItem(view, job, {kGold, 40, {}, 0x14}));
    CHECK_FALSE(CompletedItem(view, job, {ItemId{26}, 40, {}, 0}));
    CHECK_FALSE(CompletedItem(view, job, {kGold, 40, copy, 0}));
    job.cause.world = WorldId{99};
    CHECK_FALSE(CompletedItem(view, job, retired));
    CHECK(DecideScriptOrder(host, host, gift, {}, {}).items);
    CHECK_FALSE(DecideScriptOrder(host, guest, gift, {}, {}).items);
    auto invalid = gift;
    invalid.count = 0;
    CHECK_FALSE(DecideScriptOrder(host, host, invalid, {}, {}).items);
    invalid = gift;
    invalid.target = npc;
    CHECK_FALSE(DecideScriptOrder(host, host, invalid, {}, {}).items);
    gift.operation = ScriptOp::Add;
    job.cause.world = world;
    job.items = gift;
    CHECK_FALSE(CompletedItem(view, job, retired));
    CHECK_FALSE(DecideScriptOrder(host, host, gift, {}, {}).items);
}

TEST_CASE("Only a matched filter on the calling quest groups a player's goods", "[scripts][req:party/party-payment:R5]")
{
    auto view = Party();
    const auto amounts = std::make_shared<ScriptBalances>(*view.balances);
    amounts->spendable[ItemId{26}] = 9;
    view.balances = amounts;
    const ScriptCause cause{world, {ActionId{7}, npc, guest, second}};
    NativeCall count{{"ObjectReference", "GetItemCount"}, copy, 26};
    CHECK(PlanNative(view, cause, count).answer == 4);
    count.watch = {500, 0};
    CHECK(PlanNative(view, cause, count).answer == 9);
    CHECK(DirectTest{47, true, false, false, 26, count.watch}.Judge(view, cause).value == 9.f);
    count.watch = {0xff001234, 0};
    CHECK(PlanNative(view, cause, count).answer == 4);
}

TEST_CASE("Only a guest's active character can forward a weather native", "[scripts][time]")
{
    const auto hostView = Party();
    auto away = hostView;
    away.local = guest;
    const ScriptCause own{world, {{}, {}, guest, second}, -1, true};
    NativeCall force{{"Weather", "ForceActive"}, 0x10dbed};
    force.overrideWeather = true;
    const auto intent = PlanNative(away, own, force);
    REQUIRE(intent.suppress);
    CHECK(intent.weather == WeatherSpell{second, force.self, WeatherAction::Force, true, false});
    CHECK_FALSE(PlanNative(away, {world}, force).weather);
    CHECK_FALSE(PlanNative(away, own, {{"Weather", "GetCurrentWeather"}}).weather);
    const auto local = PlanNative(hostView, {world}, force);
    CHECK_FALSE(local.suppress);
    CHECK_FALSE(local.weather);
    away.party.back().alive = false;
    CHECK_FALSE(PlanNative(away, own, force).weather);
    away.party.back().alive = true;
    away.party.back().body.life = LifeId{66};
    CHECK_FALSE(PlanNative(away, own, force).weather);
}

TEST_CASE("Only a guest endpoint replaces a native base item transfer",
          "[script-items][req:party/who-the-player-is:R2]")
{
    auto view = Party();
    view.targets[0xff100001] = npc;
    const ScriptCause cause{world, {{}, {}, guest, second}};
    const NativeCall give{{"ObjectReference", "AddItem"}, 0x14, 26};
    const NativeCall put{{"ObjectReference", "RemoveItem"}, 0x14, 26, 0xff100001};
    const NativeCall take{{"ObjectReference", "RemoveItem"}, 0xff100001, 26, copy};
    CHECK(PlanNative(view, cause, give).items == ScriptAction{ScriptOp::Add, guest, second, {}, ItemId{26}});
    CHECK(PlanNative(view, cause, put).items == ScriptAction{ScriptOp::Store, guest, second, npc, ItemId{26}});
    CHECK(PlanNative(view, {world}, take).items == ScriptAction{ScriptOp::Take, guest, second, npc, ItemId{26}});
    CHECK_FALSE(PlanNative(view, {world}, put).items);
    CHECK_FALSE(PlanNative(view, {world}, give).items);
    CHECK_FALSE(PlanNative(view, {world}, give).suppress);
    CHECK(PlanNative(view, cause, {{"ObjectReference", "RemoveItem"}, 0xff100001, 0, copy}).suppress);
    CHECK_FALSE(PlanNative(view, {world}, {{"ObjectReference", "RemoveItem"}, 0xff100001, 0, 0x14}).suppress);
    CHECK(PlanNative(view, cause, {{"ObjectReference", "RemoveItem"}, 0x14, 26, copy}).suppress);
    CHECK(PlanNative(view, cause, {{"ObjectReference", "RemoveItem"}, 0x14, 26, 0xff000ddd}).suppress);
    view.local = guest;
    auto personal = cause;
    personal.personal = true;
    CHECK_FALSE(PlanNative(view, personal, give).items);
    CHECK_FALSE(PlanNative(view, personal, give).suppress);
    CHECK(PlanNative(view, cause, give).suppress);
}

TEST_CASE("A script move needs the host, the same endpoints and a positive native count",
          "[script-items][req:general/once:R4]")
{
    const ActorFacts player{second, guest, true, true}, target{npc, host, false, true};
    ScriptAction action{ScriptOp::Take, guest, second, npc, ItemId{26}, 2};
    CHECK(DecideScriptOrder(host, host, action, player, target).items);
    CHECK_FALSE(DecideScriptOrder(host, guest, action, player, target).items);
    CHECK_FALSE(DecideScriptOrder(host, host, action, player, {}).items);
    action.target.life = LifeId{9};
    CHECK_FALSE(DecideScriptOrder(host, host, action, player, target).items);
    action.target = {SubjectId{0x1a001}};
    CHECK(DecideScriptOrder(host, host, action, player, {}).items);
    action.count = UINT32_MAX;
    CHECK_FALSE(DecideScriptOrder(host, host, action, player, {}).items);
    action.count = 1;
    action.operation = ScriptOp::Add;
    CHECK_FALSE(DecideScriptOrder(host, host, action, player, {}).items);
    action.target = {};
    CHECK(DecideScriptOrder(host, host, action, player, {}).items);
    CHECK_FALSE(DecideScriptOrder(host, guest, action, player, {}).items);
}

TEST_CASE("A queued gift checks its evaluated item and stays with its player through a return",
          "[script-items][req:party/who-the-player-is:R2]")
{
    auto view = Party();
    ScriptCallbacks vm(view);
    const auto plan = PlanNative(view, {world, {{}, {}, guest, second}}, {{"ObjectReference", "AddItem"}, 0x14, 26});
    REQUIRE(plan.items);
    const DelayedScript job{42, plan.cause, false, {}, false, plan.items};
    vm.CompleteItem(job, {kGold, 3, {}, copy});
    vm.CompleteItem(job, {ItemId{26}, UINT32_MAX, {}, copy});
    vm.CompleteItem(job, {ItemId{26}, 1, {}, 0x14});
    CHECK(vm.Drain().empty());
    vm.Queue(99, job);
    view.party.back().body.life = LifeId{3};
    view.party.back().copy.reset();
    vm.Publish(view);
    const auto run = vm.Run(99, 42);
    REQUIRE(run);
    vm.CompleteItem(*run, {ItemId{26}, 3, {}, 0});
    const ScriptAction expected{ScriptOp::Add, guest, view.party.back().body, {}, ItemId{26}, 3};
    CHECK(vm.Drain() == std::vector{expected});
    view.party.pop_back();
    vm.Publish(view);
    vm.CompleteItem(job, {ItemId{26}, 3, {}, copy});
    CHECK(vm.Drain().empty());
}

TEST_CASE("A leveled reward handed to a guest gives everyone what the list rolled, never the list",
          "[script-items][rewards][req:party/the-partys:R2][req:party/the-partys:R5]")
{
    const auto view = Party();
    const ItemId list{0x10e0e5};
    NativeCall give{{"ObjectReference", "AddItem"}, 0x14, static_cast<uint32_t>(list)};
    give.origin = RewardSource{.self = copy, .questFragment = true};
    const auto plan = PlanNative(view, {world, {{}, {}, guest, second}}, give);
    REQUIRE(plan.items);
    const DelayedScript job{42, plan.cause, false, {}, false, plan.items};
    const auto gold = CompletedItem(view, job, {list, 750, {}, copy, kGold});
    REQUIRE(gold);
    CHECK(gold->operation == ScriptOp::Gift);
    CHECK(gold->item == kGold);
    CHECK(gold->count == 750);
    CHECK_FALSE(CompletedItem(view, job, {kGold, 750, {}, copy, kGold}));
}

TEST_CASE("A delayed move verifies the two actual handles and the original NPC life",
          "[script-items][req:general/once:R4]")
{
    auto view = Party();
    view.targets[42] = npc;
    const auto plan = PlanNative(view, {world}, {{"ObjectReference", "RemoveItem"}, copy, 26, 42});
    REQUIRE(plan.items);
    const DelayedScript job{1, plan.cause, false, {}, false, plan.items};
    CHECK(CompletedItem(view, job, {ItemId{26}, 2, copy, 42}));
    CHECK_FALSE(CompletedItem(view, job, {ItemId{26}, 2, {}, 42}));
    CHECK_FALSE(CompletedItem(view, job, {ItemId{26}, 2, copy, 0}));
    CHECK_FALSE(CompletedItem(view, job, {ItemId{26}, 2, copy, 43}));
    CHECK_FALSE(CompletedItem(view, job, {ItemId{26}, 2, 0x14, 42}));
    view.targets.at(42).life = LifeId{99};
    CHECK_FALSE(CompletedItem(view, job, {ItemId{26}, 2, copy, 42}));
}

TEST_CASE("The contact argument owns a world trigger even during a nested move", "[scripts][world][triggers]")
{
    const auto view = Party();
    auto visiting = view;
    visiting.local = guest;
    const ScriptCause mover{world, {{}, {}, host, first}};
    for (const auto name : {"onTriggerEnter", "OnTrigger", "OnTriggerLeave"})
    {
        const ScriptEvent event{lever, name, true};
        CHECK_FALSE(DeliverScript(visiting, event, mover, {}));
        const auto hostEvent = DeliverScript(view, event, mover, {});
        REQUIRE(hostEvent);
        CHECK(Invocation(view, hostEvent, lever, copy).line.player == guest);
        CHECK(Invocation(view, hostEvent, lever, 0x14).line.player == host);
        CHECK(Invocation(view, hostEvent, lever, 0x12).line.player == PlayerId{});
    }
    const auto own = DeliverScript(visiting, {0xffff00000014, "OnTriggerEnter"}, {}, {});
    REQUIRE(own);
    CHECK(own->personal);
}

TEST_CASE("A solo write can learn a player or effect counter without treating a quest alias as its owner",
          "[scripts][globals][req:party/each-players-own:R9]")
{
    CHECK(ScriptEvent{0xffff00000014, "OnUpdate"}.PersonalFrame());
    CHECK(ScriptEvent{0x2001100000014, "OnEffectStart"}.PersonalFrame());
    CHECK(ScriptEvent{0x1001100000032, "onplayerloadgame"}.PersonalFrame());
    CHECK_FALSE(ScriptEvent{0x1001100000014, "OnUpdate"}.PersonalFrame());
    CHECK_FALSE(ScriptEvent{lever, "OnActivate"}.PersonalFrame());
    CHECK_FALSE(ScriptEvent{0x2001100000042, "OnEffectStart"}.PersonalFrame());
}

TEST_CASE("CTDA 74 reads the judged guest's own counters and leaves shared story flags to Skyrim",
          "[scripts][conditions][globals][req:party/who-the-player-is:R2]")
{
    auto view = Party();
    constexpr uint32_t playerIsVampire = 0xed06d, levitating = 0x2015fc8, story = 0x200587a;
    view.party.back().counters = std::make_shared<const std::map<uint32_t, float>>(
        std::map<uint32_t, float>{{playerIsVampire, 1.f}, {levitating, 0.f}});
    const ScriptCause line{world, {{}, npc, guest, second}};
    CHECK(DirectTest::Counter(view, line, playerIsVampire) == 1.f);
    CHECK(DirectTest::Counter(view, line, levitating) == 0.f);
    CHECK_FALSE(DirectTest::Counter(view, line, story));
    CHECK_FALSE(DirectTest::Counter(view, {world}, levitating));
    CHECK(DirectTest::Counter(view, {world}, levitating, second) == 0.f);
    CHECK_FALSE(DirectTest::Counter(view, {world, {{}, npc, host, first}}, levitating, second));
    CHECK_FALSE(DirectTest::Counter(view, {WorldId{92}}, levitating, second));
    view.party.back().body.life = LifeId{4};
    CHECK_FALSE(DirectTest::Counter(view, line, playerIsVampire));
}

TEST_CASE("Only the host's story can dress the party through a player's body",
          "[script-items][req:party/the-partys:R4]")
{
    auto view = Party();
    NativeCall call{{"Actor", "EquipItem"}, copy, 0xcee80};
    call.kind.task = NativeTask::Dress;
    CHECK_FALSE(PlanNative(view, {world}, call).items);
    call.origin = RewardSource{.self = copy};
    CHECK_FALSE(PlanNative(view, {world}, call).items);
    call.origin->questFragment = true;
    call.preventRemoval = true;
    CHECK_FALSE(PlanNative(view, {world}, call).items);
    call.preventRemoval = false;
    const auto plan = PlanNative(view, {world}, call);
    REQUIRE(plan.items);
    CHECK(*plan.items == ScriptAction{ScriptOp::Dress, guest, second, {}, ItemId{0xcee80}, 1});
    CHECK_FALSE(PlanNative(view, {.world = world, .setup = true}, call).items);
    call.origin->equipment = true;
    CHECK_FALSE(PlanNative(view, {world}, call).items);
    call.origin->equipment = false;
    call.origin->body = true;
    CHECK_FALSE(PlanNative(view, {world}, call).items);
    call.origin->body = false;
    call.self = 0x12345;
    CHECK_FALSE(PlanNative(view, {world}, call).items);
    call.self = copy;
    view.local = guest;
    CHECK_FALSE(PlanNative(view, {world}, call).items);
}

TEST_CASE("An effect starts a private quest whose alias and returning timers still work after a wait",
          "[scripts][system-quests][req:party/each-players-own:R9]")
{
    auto view = Party();
    view.local = guest;
    constexpr uint32_t quest = 0x2000abc;
    ScriptCallbacks vm(view, {quest});
    constexpr uint64_t effect = 0x2001200000014, alias = 0x0000000502000abc;
    const auto start = vm.Event({effect, "OnEffectStart"}, {});
    REQUIRE(start);
    vm.Query(1, start, effect, {});
    vm.Start(1, 2);
    NativeCall begin{{"Quest", "Start"}, quest};
    begin.bodyQuest = vm.BodyQuest(quest);
    const auto call = vm.Native(2, effect).Plan(begin);
    REQUIRE_FALSE(call.suppress);
    CHECK(call.cause.personal);
    CHECK_FALSE(call.cause.story);
    vm.End(2);
    for (const auto name : {"OnObjectEquipped", "OnLocationChange", "OnItemAdded", "OnUpdateGameTime"})
    {
        const auto event = vm.Event({alias, name}, {});
        REQUIRE(event);
        CHECK(event->personal);
        CHECK(event->line.player == guest);
    }
    vm.Query(3, {}, alias, {}, "OnUpdate");
    vm.Start(3, 4);
    CHECK(vm.Native(4, 0).cause.personal);
    CHECK(vm.Native(5, alias).cause.personal);
    CHECK_FALSE(vm.Event({alias + 1, "OnObjectEquipped"}, {}));
    CHECK_FALSE(vm.Event({0x2001202000abc, "OnEffectStart"}, {}));
    CHECK_FALSE(vm.BodyQuest(0x5c625));
    CHECK(vm.Native(4, alias).Plan({{"Quest", "SetCurrentStageID"}, 0x5c625}).cause.story);
}

TEST_CASE("Only a live deed may send a feeding to another player's body",
          "[scripts][system-quests][req:party/each-players-own:R9]")
{
    ScriptCallbacks vm(Party());
    const ScriptCause picked{world, {{}, npc, guest, second}};
    const BodyMethod feed{kVampireQuest, "PlayerVampireQuestScript", "VampireFeed", {}};
    const BodyMethod cure{kVampireQuest, "PlayerVampireQuestScript", "VampireCure", {{ArgumentKind::Player}}};
    CHECK_FALSE(vm.InvokeBody(picked, feed));
    const auto sent = vm.DrainBodies();
    REQUIRE(sent.size() == 1);
    CHECK(sent.front().body == second);
    CHECK(sent.front().method == feed);
    auto gone = picked;
    gone.line.character = npc;
    CHECK_FALSE(vm.InvokeBody(gone, feed));
    gone.departed = guest;
    gone.line.player = {};
    CHECK_FALSE(vm.InvokeBody(gone, feed));
    CHECK(vm.DrainBodies().empty());
    auto personal = picked;
    personal.personal = true;
    personal.line.player = host;
    personal.line.character = first;
    CHECK(vm.InvokeBody(personal, cure));
    CHECK(vm.DrainBodies().empty());
    CHECK(vm.InvokeBody({world}, cure));
    REQUIRE(vm.DrainBodies().size() == 1);
}

TEST_CASE("A direct update query keeps the registered guest owner and stops at a one-shot delivery",
          "[scripts][req:party/each-players-own:R9]")
{
    auto view = Party();
    view.local = guest;
    ScriptCallbacks vm(view);
    constexpr uint64_t alias = 0x0000000200044000;
    vm.Query(1, {}, alias, {}, "OnPlayerLoadGame");
    vm.Start(1, 10);
    const auto loaded = vm.Native(10, alias).cause;
    REQUIRE(loaded.personal);
    CHECK(loaded.setup);
    vm.Registered(alias, RegistrationFor("RegisterForSingleUpdate"), loaded);
    vm.End(10);
    vm.Query(2, {}, alias, {}, "OnUpdate");
    vm.Start(2, 11);
    const auto timer = vm.Native(11, alias).cause;
    CHECK(timer.personal);
    CHECK(timer.timer);
    CHECK(timer.setup);
    CHECK(timer.line.character == second);
    vm.Query(3, {}, alias, {}, "OnUpdate");
    vm.Start(3, 12);
    CHECK_FALSE(vm.Native(12, alias).cause.personal);
}

TEST_CASE("Equipping a scripted item runs for the real wearer, never the other game's copy",
          "[scripts][req:party/each-players-own:R9]")
{
    auto view = Party();
    CHECK_FALSE(view.DeliverEquipment(copy));
    CHECK(view.DeliverEquipment(0x13486));
    view.local = guest;
    CHECK_FALSE(view.DeliverEquipment(0x13486));
    CHECK(view.DeliverEquipment(0x14));
    ScriptCallbacks vm(view);
    for (const auto name : {"OnEquipped", "OnUnequipped"})
    {
        constexpr uint64_t armor = 0xfffffe000940;
        const auto event = vm.Event({armor, name}, {});
        REQUIRE(event);
        vm.Query(1, event, armor, std::array{0x14u}, name);
        vm.Start(1, 2);
        const auto owner = vm.Native(2, armor).cause;
        CHECK(owner.personal);
        CHECK(owner.line.character == second);
        vm.End(2);
        CHECK_FALSE(vm.Event({armor, "OnActivate"}, {}));
    }
}

TEST_CASE("A body quest's return race belongs to the player who began that change",
          "[system-quests][req:party/each-players-own:E5][req:party/each-players-own:R9]")
{
    constexpr uint32_t khajiit = 0x13745, nord = 0x13746, wolf = 0xcdd84, lord = 0x200283a;
    for (const auto beast : {wolf, lord})
    {
        ShapeChange shift;
        CHECK(shift.Race(second, beast, khajiit, beast) == beast);
        CHECK(shift.Race(first, beast, beast, nord) == nord);
        CHECK(shift.Race(second, beast, beast, nord) == khajiit);
        CHECK(shift.Race(second, beast, nord, beast) == beast);
        CHECK(shift.Race(second, beast, beast, 0) == nord);
        CHECK(shift.Race(second, beast, nord, khajiit) == khajiit);
    }
}

TEST_CASE("A body helper may start without claiming an existing journal quest or the engine's wrappers",
          "[scripts][system-quests][req:party/each-players-own:R9]")
{
    CHECK_FALSE(ScriptMethod{"Quest", "SetStage"}.Helper());
    CHECK_FALSE(ScriptMethod{"quest", "GetStage"}.Helper());
    CHECK_FALSE(ScriptMethod{"ReferenceAlias", "GetReference"}.Helper());
    CHECK_FALSE(ScriptMethod{"Form", "RegisterForUpdate"}.Helper());
    CHECK_FALSE(ScriptMethod{"", "Apply"}.Helper());
    CHECK(ScriptMethod{"CharacterEffects", "Apply"}.Helper());
    CHECK(BodyRecord({"DLC1PlayerVampireQuest", false, true}));
    CHECK_FALSE(BodyRecord({"DLC1PlayerVampireQuest", false, true, true}));
    CHECK(BodyRecord({"", true}));
    CHECK_FALSE(BodyRecord({"SurvivalModeMainQuest", false}));
    CHECK_FALSE(BodyRecord({"NewQuest", true, true}));
    CHECK_FALSE(BodyRecord({"NewQuest", true, false, true}));
    CHECK_FALSE(BodyRecord({"VC01"}));
    auto view = Party();
    view.local = guest;
    const auto personal = LocalScript(view, {});
    NativeCall start{{"Quest", "Start"}, 200};
    CHECK(PlanNative(view, personal, start).cause.story);
    CHECK(PlanNative(view, personal, start).suppress);
    start.bodyQuest = true;
    CHECK_FALSE(PlanNative(view, personal, start).suppress);
}

TEST_CASE("A stage request must be the living sender's own and cannot carry an item operation",
          "[scripts][req:party/each-players-own:R9]")
{
    ScriptAction request{ScriptOp::Stage, guest, second};
    request.stage = {0x04000032, 0x1001, 25};
    const ActorFacts player{second, guest, true, true};
    CHECK(DecideScriptOrder(host, guest, request, player, {}).stage);
    CHECK_FALSE(DecideScriptOrder(host, host, request, player, {}).stage);
    CHECK_FALSE(DecideScriptOrder(host, guest, request, {first, guest, true, true}, {}).stage);
    CHECK_FALSE(DecideScriptOrder(host, guest, request, {second, guest, true, false}, {}).stage);
    request.count = 1;
    CHECK_FALSE(DecideScriptOrder(host, guest, request, player, {}).stage);
    request.count = 0;
    request.stage.quest = 0xff000321;
    CHECK_FALSE(DecideScriptOrder(host, guest, request, player, {}).stage);
}

TEST_CASE("The body relay rejects events, wrappers, invalid scalars and unrelated actors",
          "[scripts][system-quests][req:party/each-players-own:R9]")
{
    const ScriptCallbacks vm(Party());
    auto invocation = vm.Native(9, lever);
    CHECK(invocation.CheckActor(0x13486) == BodyDrop::Argument);
    CHECK(invocation.CheckActor(0) == BodyDrop::Argument);
    CHECK_FALSE(invocation.CheckActor(copy));
    CHECK(invocation.cause.line.character == second);
    CHECK_FALSE(invocation.CheckActor(0x14));
    CHECK(invocation.cause.line.character == second);
    invocation.cause.line.character = first;
    CHECK(invocation.CheckActor(copy) == BodyDrop::Owner);

    BodyMethod method{0x4000032, "ShiftQuest", "BeginShift", {{ArgumentKind::Player}}};
    REQUIRE(ValidMethod(method));
    for (const auto* name : {"OnUpdate", "oninit", "Fragment_1", "::State", ""})
    {
        auto event = method;
        event.name = name;
        CHECK_FALSE(ValidMethod(event));
    }
    method.arguments = {{ArgumentKind::Player, 0xff123456}};
    CHECK_FALSE(ValidMethod(method));
    method.arguments = {{ArgumentKind::Boolean, 2}};
    CHECK_FALSE(ValidMethod(method));
    method.arguments = {{ArgumentKind::Float, 0x7fc00000}};
    CHECK_FALSE(ValidMethod(method));
    method.arguments.clear();
    method.script = "Quest";
    CHECK_FALSE(ValidMethod(method));
    method.script = "ShiftQuest";
    method.quest = 0xff123456;
    CHECK_FALSE(ValidMethod(method));
}

TEST_CASE("Unsupported calls stay local only for their own recipient",
          "[scripts][system-quests][req:party/each-players-own:R9]")
{
    const ScriptCause picked{world, {{}, npc, guest, second}};
    const ScriptCause here{world, {{}, npc, host, first}};
    const BodyMethod method{kWerewolfQuest, "ShiftScript", "Begin", {}};
    ScriptCallbacks vm(Party());
    CHECK_FALSE(BodySignature{}.Problem());
    CHECK(BodySignature{.states = true}.Problem() == BodyDrop::State);
    CHECK(BodySignature{.result = true}.Problem() == BodyDrop::Result);
    CHECK(BodySignature{.parameters = kBodyArguments + 1}.Problem() == BodyDrop::Arity);
    CHECK(BodySignature{.indirect = true}.Problem() == BodyDrop::Member);
    for (const auto reason : {BodyDrop::State, BodyDrop::Result, BodyDrop::Arity, BodyDrop::Member, BodyDrop::Argument})
    {
        CHECK(vm.InvokeBody(here, method, reason));
        CHECK_FALSE(vm.InvokeBody(picked, method, reason));
        CHECK(vm.PersonalStatus().Count(reason) == 1);
    }
    auto malformed = method;
    malformed.arguments.push_back({ArgumentKind::Float, 0x7fc00000});
    CHECK_FALSE(vm.InvokeBody(picked, malformed));
    CHECK(vm.PersonalStatus().Count(BodyDrop::Argument) == 2);
    auto travelling = Party();
    travelling.party[1].travelling = true;
    vm.Publish(travelling);
    CHECK_FALSE(vm.InvokeBody(picked, method));
    CHECK(vm.PersonalStatus().Count(BodyDrop::Travelling) == 1);
    vm.Publish(Party());
    CHECK(vm.DrainBodies().empty());
}

TEST_CASE("Only a personal guest call at its own body can ask for placement",
          "[scripts][summon][req:party/each-players-own:R9]")
{
    auto view = Party();
    view.local = guest;
    const ScriptPlacement actor{.base = 0x1e7d5, .actor = true};
    ScriptInvocation call{std::make_shared<const ScriptView>(view), Invocation(view, {}, 0xffff00000014, 0)};
    const auto request = call.Place(0x14, actor);
    REQUIRE(request);
    CHECK(request->player == second);
    CHECK_FALSE(call.Place(copy, actor));
    CHECK_FALSE(call.Place(0x14, {.base = 0xff002381}));
    CHECK_FALSE(call.Place(0x14, {.base = 0x3b, .count = UINT32_MAX}));
    CHECK_FALSE(call.Place(0x14, {.base = 0x3b, .count = 0}));
    CHECK_FALSE(call.Place(0x14, {.base = 0x3b, .count = 2}));
    CHECK_FALSE(call.Place(0x14, {.base = 0x3b, .persistent = true}));
    call.cause.setup = true;
    CHECK_FALSE(call.Place(0x14, actor));
    call.cause.setup = false;
    call.cause.line.character = first;
    CHECK_FALSE(call.Place(0x14, actor));
    call.cause = {world};
    CHECK_FALSE(call.Place(0x14, actor));
}

TEST_CASE("The host checks the current guest and the shape of the placement before calling Skyrim",
          "[scripts][summon][req:general/same-on-every-game:R4]")
{
    const CreatedReference marker{{0xff000112, 2}, false, true};
    CHECK(TemporaryMarker({.base = 0x3b}, marker));
    CHECK_FALSE(TemporaryMarker({.base = 0x3b, .count = 2}, marker));
    CHECK_FALSE(TemporaryMarker({.base = 0x3b, .persistent = true}, marker));
    CHECK_FALSE(TemporaryMarker({.base = 0x3b, .disabled = true}, marker));
    CHECK_FALSE(TemporaryMarker({.base = 0x3b}, {marker.address}));
    auto view = Party();
    ScriptPlace call{second, 1, {.base = 0x1e7d5, .actor = true}};
    REQUIRE(PlacementOwner(view, guest, call) == &view.party.back());
    CHECK_FALSE(PlacementOwner(view, PlayerId{3}, call));
    CHECK_FALSE(PlacementOwner(view, host, call));
    call.what.disabled = true;
    CHECK_FALSE(PlacementOwner(view, guest, call));
    call.what = {.base = 0x3b};
    view.party.back().travelling = true;
    CHECK_FALSE(PlacementOwner(view, guest, call));
    view.party.back().travelling = false;
    view.party.back().alive = false;
    CHECK_FALSE(PlacementOwner(view, guest, call));
    view.party.back().alive = true;
    view.party.back().body.life = LifeId{3};
    CHECK_FALSE(PlacementOwner(view, guest, call));
    CHECK_FALSE(PlacementExpired(5099, 100));
    CHECK(PlacementExpired(5100, 100));
}

TEST_CASE("An actor result waits for its exact life and rejects a replaced registration",
          "[scripts][summon][req:general/same-on-every-game:E4]")
{
    constexpr ActorLife made{NpcSubject(0xff001200), LifeId{3}};
    const ScriptPlaced reply{second, 4, made};
    CopyView view{world, guest, host, second};
    CHECK_FALSE(PlacedCopy(view, reply, {}));
    auto& row = view.actors[made.actor];
    row.binding = ActorKey{world, made, copy, 1};
    row.record.actor.body = made;
    CHECK_FALSE(PlacedCopy(view, reply, {}));
    row.ready = true;
    CHECK(PlacedCopy(view, reply, {}) == LocalPlacement{row.binding});
    view.retired.emplace(made.actor, made.life);
    CHECK(PlacedCopy(view, reply, {}) == LocalPlacement{});
    view.retired.clear();
    row.record.actor.body.life = LifeId{4};
    CHECK(PlacedCopy(view, reply, {}) == LocalPlacement{});
}

TEST_CASE("Personal NPC call counts keep the declaring type, repeated calls and excess observations",
          "[scripts][req:party/each-players-own:R9]")
{
    NpcMethods methods;
    methods.Count("Actor", "SetActorValue");
    methods.Count("ObjectReference", "MoveTo");
    methods.Count("Other", "MoveTo");
    REQUIRE(methods.named.size() == 3);
    CHECK(methods.named[1].type == "ObjectReference");
    CHECK(methods.named[2].type == "Other");
    methods.Count("Actor", "");
    methods.Count(std::string(129, 'a'), "MoveTo");
    CHECK(methods.other == 2);
    for (size_t i = 3; i < NpcMethods::kLimit; ++i)
        methods.Count("Mod", std::to_string(i));
    methods.Count("Actor", "Delete");
    methods.Count("Actor", "Delete");
    methods.Count("Actor", "SetActorValue");
    REQUIRE(methods.named.size() == NpcMethods::kLimit);
    CHECK(methods.named.front().calls == 2);
    CHECK(methods.named[1].calls == 1);
    CHECK(methods.other == 4);
}

TEST_CASE("Only the three Game globals with a guest deed go to the owner",
          "[scripts][player-stats][req:party/each-players-own:R2]")
{
    auto view = Party();
    const ScriptCause cause{world, {{}, {}, guest, second}};
    CHECK(NativeKind("Game", "quERyStat").stat == StatKind::Query);
    CHECK(NativeKind("game", "IncrementStat").stat == StatKind::Increment);
    CHECK(NativeKind("Game", "AddAchievement").stat == StatKind::Achievement);
    CHECK(NativeKind("Mod", "QueryStat").stat == StatKind::None);
    CHECK(NativeKind("Game", "QueryStatEx").stat == StatKind::None);
    const NativeCall read{{"Game", "QueryStat"}};
    const auto guestRead = PlanNative(view, cause, read);
    CHECK(guestRead.remote);
    CHECK_FALSE(guestRead.suppress);
    CHECK_FALSE(PlanNative(view, {world, {{}, {}, host, first}}, read).remote);
    view.party.front().alive = false;
    CHECK_FALSE(PlanNative(view, {world}, read).remote);
    view.party.back().travelling = true;
    CHECK(PlanNative(view, cause, read).suppress);
    view.party.back().travelling = false;
    view.local = guest;
    ScriptCallbacks calls(view);
    ScriptCause local{world, cause.line, -1, true};
    local.guestStat = StatKind::Query;
    calls.Query(7, local, 0, {});
    calls.Start(7, 8);
    const auto personal = calls.Native(8, 0).Plan(read);
    CHECK(personal.cause.guestStat == StatKind::Query);
    CHECK_FALSE(personal.remote);
    CHECK_FALSE(personal.suppress);
    CHECK(PlanNative(view, cause, read).suppress);
}

TEST_CASE("Stat calls carry bounded names and signed amounts, never a script or method to execute",
          "[scripts][player-stats][req:party/each-players-own:R2]")
{
    CHECK(ValidStat({StatKind::Query, "Bribes"}));
    CHECK(ValidStat({StatKind::Increment, "Custom entry", -3}));
    CHECK(ValidStat({StatKind::Achievement, "", 28}));
    CHECK_FALSE(ValidStat({StatKind::Query, ""}));
    CHECK_FALSE(ValidStat({StatKind::Query, "Bribes", 1}));
    CHECK_FALSE(ValidStat({StatKind::Increment, std::string("x\0y", 3), 1}));
    CHECK_FALSE(ValidStat({StatKind::Increment, std::string(1024, 'x'), 1}));
    CHECK_FALSE(ValidStat({StatKind::Achievement, "Bribes", 28}));
    CHECK_FALSE(ValidStat({StatKind::Achievement, "", -1}));
    CHECK_FALSE(ValidStat({StatKind::Achievement, "", 76}));
    CHECK_FALSE(ValidStat({std::bit_cast<StatKind>(uint8_t{44}), "Bribes"}));

    const ActorFacts owner{second, guest, true, true};
    const PlayerStat query{StatKind::Query, "Bribes", 0, second, 9};
    CHECK(AcceptStat(query, {9, second, -1}, guest, guest, owner));
    CHECK_FALSE(AcceptStat(query, {8, second, 1}, guest, guest, owner));
    CHECK_FALSE(AcceptStat(query, {9, second, 1, "overwrite"}, guest, guest, owner));
    CHECK_FALSE(AcceptStat(query, {9, second, 1}, guest, guest, {first, guest, true, true}));
}
