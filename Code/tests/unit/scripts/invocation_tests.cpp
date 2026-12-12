#include <array>
#include <catch2/catch.hpp>
#include <scripts/ScriptCallbacks.h>
#include <scripts/rules/Invocation.h>

using namespace Coop;

namespace
{
constexpr WorldId world{7};
constexpr PlayerId host{1}, guest{2};
constexpr ActorLife first{SubjectId{10}, LifeId{1}}, second{SubjectId{20}, LifeId{2}}, npc{SubjectId{30}, LifeId{1}};
constexpr uint32_t copy = 0xff001234;
constexpr uint64_t lever = 0xffff00000042;
ScriptView Party()
{
    ScriptView view{world, host, host};
    view.party = {{host, first}, {guest, second, ActorKey{world, second, copy}, 15, 42.f, {{78, 1}}}};
    auto amounts = std::make_shared<ScriptBalances>();
    amounts->gold = 11;
    amounts->bags[guest] = {{kGold, 5}, {ItemId{26}, 4}};
    view.balances = amounts;
    return view;
}
} // namespace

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
    const auto read = vm.Native(11, {"Game", "getplayer"}, lever);
    CHECK(read.task == NativeTask::Player);
    CHECK(read.cause.line.character == second);
    CHECK_FALSE(read.cause.personal);
    CHECK(vm.Native(21, {"Game", "GetPlayer"}, lever).cause.line.character == first);
    const auto stage = vm.Native(11, {"Quest", "SetCurrentStageID"}, lever);
    vm.Query(3, stage.cause, 77, {});
    vm.End(11);
    vm.Start(3, 31);
    CHECK(vm.SamePlayer(31, copy, 0x14));
    vm.Query(3, {}, lever, {});
    vm.Start(3, 11);
    CHECK_FALSE(vm.SamePlayer(11, copy, 0x14));
    auto next = Party();
    next.party.back().body.life = LifeId{3};
    vm.Publish(next);
    CHECK_FALSE(vm.SamePlayer(31, copy, 0x14));
}

TEST_CASE("Timers replace the registration of that clock and delayed casts outlive their stack",
          "[scripts][req:party/who-the-player-is:R2]")
{
    ScriptCallbacks vm(Party());
    const ScriptCause picked{world, {ActionId{7}, npc, guest, second, 2, 3, 4, 5}, 1};
    const ScriptCause other{world, {ActionId{8}, npc, host, first}};
    vm.Registered(lever, "RegisterForUpdate", picked);
    vm.Registered(lever, "RegisterForSingleUpdateGameTime", picked);
    vm.Registered(lever, "registerforsingleupdate", other);
    const auto tick = vm.Event({lever, "OnUpdate"}, {});
    REQUIRE(tick);
    CHECK(tick->line.player == host);
    CHECK(tick->timer);
    CHECK_FALSE(vm.Event({lever, "OnUpdate"}, {})->timer);
    const auto game = vm.Event({lever, "OnUpdateGameTime"}, {});
    REQUIRE(game);
    CHECK(game->line.info == 3);
    CHECK(game->stage == 1);
    vm.Registered(lever, "RegisterForUpdate", picked);
    CHECK(vm.Event({lever, "OnUpdate"}, {})->timer);
    CHECK(vm.Event({lever, "OnUpdate"}, {})->timer);
    vm.Registered(lever, "UnregisterForUpdate", other);
    CHECK_FALSE(vm.Event({lever, "OnUpdate"}, {})->timer);
    vm.Queue(99, DelayedScript{7, picked});
    vm.Queue(100, DelayedScript{8, other});
    CHECK_FALSE(vm.Run(100, 7));
    CHECK_FALSE(vm.Run(100, 8));
    const auto cast = vm.Run(99, 7);
    REQUIRE(cast);
    CHECK(cast->cause.line.character == second);
    CHECK_FALSE(vm.Run(99, 7));
}

TEST_CASE("A guest delivers personal effects and startup without running the world's activation",
          "[scripts][req:party/each-players-own:R9]")
{
    auto view = Party();
    view.local = guest;
    view.party.back().copy.reset();
    ScriptCallbacks vm(view);
    CHECK_FALSE(vm.Event({lever, "OnActivate"}, {}));
    const auto effect = vm.Event({0x2001200000014, "OnEffectStart"}, {});
    REQUIRE(effect);
    CHECK(effect->line.player == guest);
    CHECK(effect->personal);
    CHECK(vm.Event({lever, "OnPlayerLoadGame"}, {})->personal);
    CHECK(vm.Event({lever, "OnKeyDown", true}, {})->personal);
    vm.Registered(lever, "RegisterForUpdate", *effect);
    CHECK(vm.Event({lever, "OnUpdate"}, {})->personal);
    CHECK_FALSE(vm.Event({lever, "OnUpdateGameTime"}, {}));
}

TEST_CASE("Only the story asks the whole party for gold, the addressee keeps personal goods and skills",
          "[scripts][req:party/party-payment:R3][req:party/party-payment:R4]")
{
    const auto view = Party();
    ScriptCause cause{world, {ActionId{7}, npc, guest, second}};
    const auto query = [&](NativeCall call) { return PlanNative(view, cause, call); };
    CHECK(query({"Actor", "GetGoldAmount", copy}).answer == 11);
    CHECK(query({"ObjectReference", "GetItemCount", 0x14, 15}).answer == 11);
    CHECK(query({"ObjectReference", "GetItemCount", copy, 26}).answer == 4);
    CHECK_FALSE(query({"ObjectReference", "GetItemCount", 99, 15}).answer);
    CHECK(query({"Actor", "HasPerk", copy, 78}).answer == 1);
    CHECK(query({"Actor", "GetLevel", 0x14}).answer == 15);
    CHECK(query({"ObjectReference", "RemoveItem", 0x14, 15}).debit);
    CHECK_FALSE(query({"ObjectReference", "RemoveItem", 0x14, 15, true}).debit);
    cause.personal = true;
    CHECK(query({"ObjectReference", "GetItemCount", copy, 15}).answer == 5);
    CHECK_FALSE(query({"Quest", "SetCurrentStageID"}).cause.personal);
    cause = ScriptCause{world};
    CHECK(query({"Actor", "GetGoldAmount", 0x14}).answer == 11);
}
