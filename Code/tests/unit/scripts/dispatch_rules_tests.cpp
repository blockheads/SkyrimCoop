#include <array>
#include <catch2/catch.hpp>
#include <scripts/rules/Dispatch.h>
#include <scripts/rules/Publication.h>
#include <scripts/rules/Sight.h>
#include <scripts/rules/Waits.h>

using namespace Coop;

namespace
{
constexpr WorldId world{3};
constexpr PlayerId host{1}, guest{2};
constexpr ActorLife local{SubjectId{1}, LifeId{1}}, second{SubjectId{2}, LifeId{2}}, npc{SubjectId{3}, LifeId{1}};
} // namespace

TEST_CASE("Only an existing guest with the same body hears net inventory changes", "[scripts]")
{
    const CopyView view{world, host, host, local};
    const StackKey item{ItemId{7}};
    auto worn = item;
    worn.worn = true;
    Bag bag{{item, 3}, {worn, 1}, {StackKey{ItemId{4}}, -1}};
    std::array profiles{ScriptProfile{host, local, bag}, ScriptProfile{guest, second, bag}};
    const auto first = PublishScripts({}, view, {}, profiles, 1, 0, true);
    REQUIRE(first);
    CHECK(first->events.empty());
    const auto& balances = *first->view.balances;
    CHECK(balances.bags.at(guest).at(item.base) == 4);
    CHECK_FALSE(balances.bags.at(guest).contains(ItemId{4}));
    CHECK(balances.spendable.at(item.base) == 6);
    bag.erase(worn);
    bag[item] = 5;
    const auto next = PublishScripts(first->view, view, {}, profiles, 2, 0, true);
    REQUIRE(next);
    REQUIRE(next->events.size() == 1);
    CHECK(next->events.front().cause.line.player == guest);
    CHECK(next->events.front().amount == 1);
    profiles.back().body.life = LifeId{3};
    const auto replaced = PublishScripts(first->view, view, {}, profiles, 2, 0, true);
    REQUIRE(replaced);
    CHECK(replaced->events.empty());
    const CopyView remote{world, guest, host, second};
    const auto player = PublishScripts({}, remote, {}, profiles, 2, 0, true);
    REQUIRE(player);
    REQUIRE(player->view.party.size() == 1);
    CHECK(player->view.party.front().body == second);
    CHECK_FALSE(player->view.balances);
}

TEST_CASE("A personal stack keeps precedence over a caller and a missing stack is untracked", "[scripts]")
{
    const std::set<uint32_t> learned{123};
    const ScriptRecords records{learned};
    const ScriptView view{world, host, host, {{host, local}, {guest, second}}};
    ScriptStack stack{{world, {{}, {}, guest, second}}, guest};
    CHECK_FALSE(records.Event(view, {123, "OnItemAdded", true}, stack.cause, {}));
    CHECK(records.Native(view, &stack, 123, 0).stack.cause.line.character == local);
    stack.cause.personal = true;
    CHECK(records.Native(view, &stack, 123, 0).stack.cause.line.character == second);
    CHECK(records.Native(view, nullptr, 77, 0).stack.cause.untracked);
    CHECK_FALSE(records.Personal((uint64_t{2} << 48) | kVampireQuest));
    CHECK(records.Personal((uint64_t{3} << 32) | kWerewolfQuest));
}

TEST_CASE("A stage relay admits a personal source once and rechecks its destination", "[scripts]")
{
    const std::set<uint32_t> learned{123};
    const ScriptRecords records{learned};
    const ScriptView view{world, guest, host, {{guest, second}}};
    ScriptCause cause{world, {{}, {}, guest, second}};
    cause.personal = true;
    CHECK_FALSE(records.RequestStage(view, cause, 123, kVampireQuest, 3));
    const auto request = records.RequestStage(view, cause, 123, 77, 3);
    REQUIRE(request);
    CHECK(records.AdmitStage(true, *request, {}) == StageEntry::Queue);
    const std::array pending{PendingStage{*request}};
    CHECK(records.AdmitStage(true, *request, pending) == StageEntry::Ignore);
    CHECK(records.DeliverStage(view, *request, false) == StageDelivery::Apply);
    auto changed = *request;
    changed.stage.quest = kVampireQuest;
    CHECK(records.DeliverStage(view, changed, false) == StageDelivery::Discard);
}

TEST_CASE("A pending menu needs a ready NPC while sight can sample a matching model", "[scripts]")
{
    CopyView view{world, guest, host, second};
    const ScriptMenu menu{ScriptOp::Barter, second, npc};
    CHECK(DeliverScriptMenu(view, menu, true, true, {}, 100).step == MenuDelivery::Wait);
    CHECK_FALSE(ReadSightTarget(view, {npc}).read);
    auto& row = view.actors[npc.actor];
    row.record.actor.body = npc;
    row.binding = ActorKey{world, npc, 0x1234};
    CHECK(ReadSightTarget(view, {npc}).read);
    CHECK(DeliverScriptMenu(view, menu, true, true, 100, 2099).step == MenuDelivery::Wait);
    row.ready = true;
    CHECK(DeliverScriptMenu(view, menu, true, true, 100, 2099).step == MenuDelivery::Show);
    CHECK(DeliverScriptMenu(view, menu, true, true, 100, 2100).step == MenuDelivery::Fail);
    row.record.player = true;
    CHECK(DeliverScriptMenu(view, menu, true, true, 100, 2099).step == MenuDelivery::Fail);
}

TEST_CASE("A sight ticket outlives repeated reads but never changes owners", "[scripts]")
{
    const ScriptMember member{guest, second};
    const SightTarget target{npc};
    const auto initial = ReadCamera({}, member, target);
    const auto first = PollCamera(initial, 50, ActionId{1});
    REQUIRE(first.issue);
    auto answered = first.camera;
    answered.answer = true;
    CHECK(ReadCamera(answered, member, target).answer == true);
    CHECK_FALSE(ReadCamera(answered, {host, second}, target).answer);
    SightWatch watch{first.camera.check};
    CHECK(RetainWatch(watch, second, 5000));
    CHECK_FALSE(RetainWatch(watch, local, 50));
    watch.sampled = 50;
    CHECK_FALSE(RetainWatch(watch, second, 5000));
    CHECK_FALSE(AwaitSight({}, 8000).answer);
    CHECK(AwaitSight(7000, 8000).answer == false);
    CHECK_FALSE(CloseScriptWorld(true).resume);
    CHECK(CloseScriptWorld(false).resume);
}
