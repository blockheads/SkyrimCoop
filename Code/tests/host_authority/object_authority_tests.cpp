#include <Messages/ObjectMessages.h>
#include <catch2/catch.hpp>
#include <fake/ActorGames.h>
#include <fake/ArrivalPackets.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>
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
    const auto activation = DecideUse(use, here, ActionId{5}, false, false);
    CHECK(activation.step == UseStep::Activate);
    CHECK(activation.capture == (ObjectOpen | ObjectHarvest | ObjectLocked));
    CHECK(DecideUse(use, here, ActionId{6}, false, false).step == UseStep::Reject);
    here.kind = ObjectKind::Passage;
    CHECK(DecideUse(use, here, ActionId{5}, false, false).step == UseStep::Reject);
    here.kind = ObjectKind::Chest;
    here.state.lock = {true, 25};
    CHECK(DecideUse(use, here, ActionId{5}, false, false).step == UseStep::Reject);
    use.verb = ObjectVerb::Unlock;
    CHECK(DecideUse(use, here, {}, false, false).step == UseStep::Reject);
    use.level = 25;
    auto unlocked = here.state;
    unlocked.lock.locked = false;
    const ActionId last{8};
    const ObjectReport unlock{use.id, here.base, last, ObjectLocked, unlocked};
    const auto chest = DecideUse(use, here, last, false, false);
    CHECK(chest.step == UseStep::Apply);
    CHECK(chest.edit == unlock);
    CHECK(chest.capture == ObjectLocked);
    use.open = true;
    here.kind = ObjectKind::Passage;
    const auto passage = DecideUse(use, here, last, false, false);
    CHECK(passage.step == UseStep::Apply);
    CHECK(passage.edit == unlock);
    CHECK(passage.capture == ObjectLocked);
    here.kind = ObjectKind::Door;
    unlocked.open = true;
    const auto door = DecideUse(use, here, last, false, false);
    CHECK(door.step == UseStep::Apply);
    CHECK(door.edit == ObjectReport{use.id, here.base, last, ObjectLocked | ObjectOpen, unlocked});
    CHECK(door.capture == (ObjectLocked | ObjectOpen));
    ++here.base;
    CHECK(DecideUse(use, here, {}, false, false).step == UseStep::Reject);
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

TEST_CASE("A script's explosion names a loaded base and exactly one place", "[traps][world]")
{
    const ScriptBlast inside{0xa036f, DropSite{0x13487, 0, {90, 55, 20}}};
    const ScriptBlast outside{0xa036f, DropSite{0, 0x3c, {-4000, 2000, 30}}};
    CHECK(AcceptBlast(inside));
    CHECK(AcceptBlast(outside));
    CHECK_FALSE(AcceptBlast(ScriptBlast{0, inside.site}));
    CHECK_FALSE(AcceptBlast(ScriptBlast{0xff000812, inside.site})); // created forms differ per game
    CHECK_FALSE(AcceptBlast(ScriptBlast{inside.base, DropSite{0x13487, 0x3c, {}}}));
    CHECK_FALSE(AcceptBlast(ScriptBlast{inside.base, DropSite{}}));
    CHECK_FALSE(AcceptBlast(ScriptBlast{inside.base, DropSite{0x13487, 0, {std::nanf(""), 0, 0}}}));
}

TEST_CASE("A console placement requires the sender's life through the native frame",
          "[world][console][req:features/tools:R6][req:features/session:R4]")
{
    using namespace Coop::Tests;
    constexpr uint32_t npc = 0xa2c8e;
    FakeWorld engine;
    FakeInventory bag;
    FixtureGame host{world, ana, ana, first, {.inventory = bag, .objects = &engine}};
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
    host.UpdateAt(0);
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
    FixtureGame host{world, ana, ana, first, {.inventory = bag, .objects = &engine}};
    REQUIRE(host.Join(ana, {first}));
    REQUIRE(host.Join(ben, {second}));
    REQUIRE(host.Join(cy, {third}));
    host.UpdateAt(0);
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
        host.UpdateAt(0);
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

TEST_CASE("Only current readers get the late reference and a missing press never runs later",
          "[world][objects][arrival][req:features/session:R4][req:general/arriving-later:R3]")
{
    using namespace Coop::Tests;
    FakeWorld engine;
    FakeInventory bag;
    FixtureGame host{world, ana, ana, first, {.inventory = bag, .objects = &engine}};
    REQUIRE(host.Join(ana, {first}));
    REQUIRE(host.Join(ben, {second}));
    REQUIRE(host.Join(cy, {third}));
    constexpr uint32_t door = 0x1a002;
    const auto send = [&](PlayerId player, ObjectUse use) {
        Session sender(world, player, ana);
        sender.Send(MessageFrom<RequestObjectUse>(use));
        host.Bind(player).Receive(sender.Outgoing().front().bytes);
    };
    send(ben, {second, {door}, ObjectVerb::Refresh});
    send(cy, {third, {door}, ObjectVerb::Activate, {}, 0x1402});
    ObjectUse refresh{third, {door}, ObjectVerb::Refresh};
    refresh.observed = ObjectOwner;
    send(cy, refresh);
    host.UpdateAt(0);
    host.BetweenFrames();
    static_cast<void>(host.Outgoing());

    SECTION("The reader left")
    {
        host.Leave(ben);
    }
    SECTION("The reader has a new life on the same connection")
    {
        host.SetPlayer(ben, {{second.actor, LifeId{71}}});
    }
    refresh.observed = ObjectScale;
    send(cy, refresh);
    host.UpdateAt(0);
    host.BetweenFrames();
    static_cast<void>(host.Outgoing());
    engine.Put(door, ObjectKind::Door);
    host.Objects().Appeared(door);
    unsigned replies{};
    for (int frame = 0; frame < 12; ++frame)
    {
        host.UpdateAt(0);
        host.BetweenFrames();
        for (const auto& packet : host.Outgoing())
        {
            const auto notice = ReadNotice(packet);
            if (const auto* state = MessageAs<NotifyObjectState>(*notice))
            {
                ++replies;
                CHECK(packet.destination == cy);
                CHECK(state->id == refresh.id);
                CHECK(state->snap);
                CHECK((state->fields & ObjectOwner) != 0);
                CHECK((state->fields & ObjectScale) != 0);
            }
        }
    }
    CHECK(replies == 1);
    CHECK(engine.activations.empty());
}
