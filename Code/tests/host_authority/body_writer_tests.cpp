#include <Messages/BodyMessages.h>
#include <fake/BodyGames.h>
#include <physics/HostBodies.h>

using namespace Coop;
using namespace Coop::Tests;
namespace
{
void SendBodyRequest(const Game& aHost, PlayerId aPlayer, const RequestMessage& aRequest)
{
    Session remote(world, aPlayer, ana);
    remote.Send(aRequest);
    for (auto& packet : remote.Outgoing())
        aHost.Bind(aPlayer).Receive(std::move(packet.bytes));
}
} // namespace

TEST_CASE_METHOD(BodyGames, "Only a real contact source and a matching player's current life can start motion",
                 "[Physics][physics][mover]")
{
    auto sample = away.native.At().sample;
    sample.tick = 101;
    BodyEdit edit{BodyChange::Touch, first, sample};
    SendBodyRequest(host, ben, MessageFrom<RequestBodyEdit>(edit));
    edit.player = second;
    edit.change = BodyChange::Wake;
    SendBodyRequest(host, ben, MessageFrom<RequestBodyEdit>(edit));
    edit.change = BodyChange::Spread;
    edit.source = saucer;
    edit.sourceAction = ActionId{37};
    SendBodyRequest(host, ben, MessageFrom<RequestBodyEdit>(edit));
    edit.change = BodyChange::Touch;
    edit.sample.parts.push_back({});
    SendBodyRequest(host, ben, MessageFrom<RequestBodyEdit>(edit));
    Frame(4);
    CHECK_FALSE(host.Physics().Current(bucket));
    away.native.At().touched = true;
    Frame(6);
    const auto accepted = home.Track();
    auto fake = accepted.latest;
    fake.tick += 500;
    fake.parts[0].position.x = 999;
    JoinObserver();
    SendBodyRequest(host, cy, MessageFrom<RequestBodySample>(fake));
    fake.action = ActionId{};
    SendBodyRequest(host, ben, MessageFrom<RequestBodySample>(fake));
    Frame(3);
    CHECK(home.Track().latest.parts == accepted.latest.parts);
}

TEST_CASE("A missing subject loses its resting pose and action even without a retirement notice",
          "[Physics][physics][corpse-rest]")
{
    Session session(world, ana, ana);
    REQUIRE(session.Admit(ana));
    REQUIRE(session.Admit(ben));
    FakeBodies native;
    const ActorRole actor{guard, ana, false, false};
    LooseItem item{bucket.subject, plainMug, true};
    bool present = true;
    HostBodies bodies(session, &native,
                      {.item = [&](SubjectId) { return &item; },
                       .actor = [&](SubjectId aId) { return present && aId == guard.actor ? &actor : nullptr; },
                       .follow = [](const BodyTrack&, bool) {}});
    const BodySample samples[]{native.Add(fallen, 20, BodyPhase::Dead).sample, native.Add(bucket, 30).sample};
    bodies.Restore(samples);
    REQUIRE(bodies.Snapshot().size() == 2);
    REQUIRE(bodies.Tracking(guard));
    REQUIRE(bodies.LastRest(bucket) != ActionId{});
    bodies.Tick(1);
    present = item.present = false;
    bodies.Tick(1002);
    present = item.present = true;
    CHECK_FALSE(bodies.Tracking(guard));
    CHECK(bodies.LastRest(bucket) == ActionId{});
    CHECK(bodies.Snapshot().empty());
    static_cast<void>(session.Outgoing());
    bodies.WriteSnapshot(ben);
    CHECK(session.Outgoing().empty());
}

TEST_CASE("Landing closes the drag and rejects a fresh grab of the dead life before the player stands",
          "[Physics][physics][corpse-drag]")
{
    Session session(world, ana, ana);
    REQUIRE(session.Admit(ana));
    REQUIRE(session.Admit(ben));
    FakeBodies native;
    ActorRole player{first, ana, true, false};
    HostBodies bodies(session, &native,
                      {.hand = [](PlayerId) { return BodyHand{second, true}; },
                       .item = [](SubjectId) -> const LooseItem* { return nullptr; },
                       .actor = [&](SubjectId) { return &player; },
                       .fallWriter = [](ActorLife, PlayerId aOwner) { return aOwner; },
                       .follow = [](const BodyTrack&, bool) {}});
    const auto drag = [&] {
        const auto& sample = native.Add({player.body.actor, player.body.life}, 33, BodyPhase::Dead).sample;
        REQUIRE(bodies.OnRequest(ben, MessageFrom<RequestBodyEdit>({BodyChange::Drag, second, sample}), 101));
    };
    drag();
    REQUIRE(bodies.Dragging(ben));
    bodies.Landed(player);
    CHECK_FALSE(bodies.Dragging(ben));
    drag();
    CHECK_FALSE(bodies.Dragging(ben));
    bodies.Retire(player.body);
    player.body.life = LifeId{123};
    drag();
    CHECK(bodies.Dragging(ben));
}

TEST_CASE_METHOD(BodyGames, "The mouse springs cannot own both an item and a corpse", "[Physics][physics][corpse-drag]")
{
    Fall(true);
    const bool dragFirst = GENERATE(true, false);
    if (dragFirst)
    {
        away.native.At(fallen).held = true;
        Frame(6);
        REQUIRE(home.Track(fallen).dragger == second);
    }
    REQUIRE(away.items.TryGrab(bucket.subject));
    Frame(6);
    if (dragFirst)
    {
        CHECK_FALSE(away.items.held);
        CHECK(home.Track(fallen).dragger == second);
    }
    else
    {
        REQUIRE(away.items.held);
        away.native.At(fallen).held = true;
        Frame(6);
        CHECK(away.native.releases == 1);
        CHECK(home.Track(fallen).dragger == ActorLife{});
        CHECK(away.items.held);
    }
}
