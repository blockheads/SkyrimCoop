#include <Messages/ObjectMessages.h>
#include <catch2/catch.hpp>
#include <fake/ActorGames.h>
#include <fake/ArrivalPackets.h>
#include <fake/FakeWorld.h>
#include <world/rules/Activation.h>
#include <world/rules/Traps.h>

using namespace Coop;

TEST_CASE("A player use names its current life, its object and the activation it saw", "[objects][world]")
{
    constexpr PlayerId guest{44};
    constexpr ActorLife body{SubjectId{17}, LifeId{2}};
    ActorFacts player{body, guest, true, true};
    ObjectUse use{body, {0x1200}, ObjectVerb::Activate, ActionId{5}, 0x800};
    ObjectFacts here{{0x1200}, 0x800, ObjectKind::Door};
    CHECK(MayUse(guest, player, use));
    CHECK_FALSE(MayUse(PlayerId{77}, player, use));
    CHECK(DecideUse(use, here, ActionId{5}, false, false) == UseStep::Activate);
    CHECK(DecideUse(use, here, ActionId{6}, false, false) == UseStep::Reject);
    here.kind = ObjectKind::Passage;
    CHECK(DecideUse(use, here, ActionId{5}, false, false) == UseStep::Reject);
    here.kind = ObjectKind::Chest;
    here.state.lock = {true, 25};
    CHECK(DecideUse(use, here, ActionId{5}, false, false) == UseStep::Reject);
    use.verb = ObjectVerb::Unlock;
    CHECK(DecideUse(use, here, {}, false, false) == UseStep::Reject);
    use.level = 25;
    CHECK(DecideUse(use, here, {}, false, false) == UseStep::Unlock);
    use.open = true;
    here.kind = ObjectKind::Passage;
    CHECK(DecideUse(use, here, {}, false, false) == UseStep::Unlock);
    here.kind = ObjectKind::Door;
    CHECK(DecideUse(use, here, {}, false, false) == UseStep::UnlockOpen);
    ++here.base;
    CHECK(DecideUse(use, here, {}, false, false) == UseStep::Reject);
    use.player.life = LifeId{1};
    CHECK_FALSE(MayUse(guest, player, use));
    use.player = body;
    use.id = {0xff000001};
    CHECK_FALSE(MayUse(guest, player, use));
    use.id.birth = ActionId{22};
    CHECK(MayUse(guest, player, use));
    player.alive = false;
    CHECK_FALSE(MayUse(guest, player, use));
}

TEST_CASE("Only the player offered this plant can commit the harvest", "[objects][world]")
{
    constexpr PlayerId guest{44};
    constexpr ActorLife body{SubjectId{17}, LifeId{2}};
    HarvestGrant grant{{700}, 12, body, ActionId{20}};
    ObjectOrder result{guest, {body, {700}, ObjectVerb::Harvested, grant.action}};
    CHECK(CompletesPick(result, grant, guest));
    CHECK_FALSE(CompletesPick(result, grant, PlayerId{22}));
    result.use.seen = ActionId{19};
    CHECK_FALSE(CompletesPick(result, grant, guest));
}

TEST_CASE("A stale or foreign contact cannot set off the host's trap", "[traps][world]")
{
    constexpr ActorLife body{SubjectId{17}, LifeId{2}};
    const ActorFacts player{body, PlayerId{44}, true, true};
    TrapTouch touch{{93}, body};
    CHECK(AcceptTouch(player.owner, player, touch));
    CHECK_FALSE(AcceptTouch(PlayerId{22}, player, touch));
    touch.target.life = LifeId{1};
    CHECK_FALSE(AcceptTouch(player.owner, player, touch));
}

TEST_CASE("A console placement requires the sender's life through the native frame",
          "[world][console][req:features/tools:R6][req:features/session:R4]")
{
    using namespace Coop::Tests;
    constexpr uint32_t npc = 0xa2c8e;
    FakeWorld engine;
    FakeInventory bag;
    Game host{world, ana, ana, first, {.inventory = bag, .objects = &engine}};
    REQUIRE(host.Join(ana, {first}));
    REQUIRE(host.Join(ben, {second}));
    engine.npcs.insert(npc);
    engine.sites[first.actor] = engine.sites[second.actor] = DropSite{0x13487, 0, {90, 55, 20}};

    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestWorldCommand>({first, WorldOp::Place, npc}));
    sender.Send(MessageFrom<RequestWorldCommand>({second, WorldOp::Place, npc, 9}));
    sender.Send(MessageFrom<RequestWorldCommand>({second, WorldOp::Place, npc, 2}));
    for (auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    host.Update();
    CHECK(engine.spawned.empty());
    SECTION("The guest is still present")
    {
        host.BetweenFrames();
        CHECK(engine.spawned == std::vector{npc, npc});
    }
    SECTION("The guest has left before Skyrim places anything")
    {
        host.Leave(ben);
        host.BetweenFrames();
        CHECK(engine.spawned.empty());
    }
}

TEST_CASE("Only the guest reattaching a door receives its current lock and cleared scale",
          "[world][objects][req:general/same-on-every-game:R4]")
{
    using namespace Coop::Tests;
    FakeWorld engine;
    FakeInventory bag;
    Game host{world, ana, ana, first, {.inventory = bag, .objects = &engine}};
    REQUIRE(host.Join(ana, {first}));
    REQUIRE(host.Join(ben, {second}));
    REQUIRE(host.Join(cy, {third}));
    host.Update();
    host.BetweenFrames();
    static_cast<void>(host.Outgoing());

    constexpr uint32_t door = 0x1a002;
    auto& here = engine.Put(door, ObjectKind::Door);
    here.model = false;
    here.state.lock = {true, 50};
    here.recorded = ObjectLocked;
    ObjectUse refresh{second, {door}, ObjectVerb::Refresh};
    refresh.observed = ObjectScale; // Only the guest still has this change.
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestObjectUse>(refresh));
    host.Bind(ben).Receive(sender.Outgoing().front().bytes);

    std::vector<ObjectReport> replies;
    for (int frame = 0; frame < 3; ++frame)
    {
        host.Update();
        host.BetweenFrames();
        for (const auto& packet : host.Outgoing())
        {
            const auto notice = ReadNotice(packet);
            if (const auto* state = MessageAs<NotifyObjectState>(*notice))
            {
                CHECK(packet.destination == ben);
                replies.push_back(*state);
            }
        }
    }
    REQUIRE(replies.size() == 1);
    CHECK(replies.front().snap);
    CHECK(replies.front().id == refresh.id);
    CHECK((replies.front().fields & ObjectScale) != 0);
    CHECK(replies.front().state.scale == 100);
    CHECK(replies.front().state.lock == here.state.lock);
}
