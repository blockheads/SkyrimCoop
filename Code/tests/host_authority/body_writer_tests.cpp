#include <Messages/BodyMessages.h>
#include <fake/BodyGames.h>
#include <fake/FakeCells.h>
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
    SendBodyRequest(host, cy, MessageFrom<RequestBodySample>(Coop::BodyPoint{fake}));
    fake.action = ActionId{};
    SendBodyRequest(host, ben, MessageFrom<RequestBodySample>(Coop::BodyPoint{fake}));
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
    FakeCells cells;
    const ActorRole actor{guard, ana, false, false};
    LooseItem item{bucket.subject, plainMug, true};
    bool present = true;
    HostBodies bodies(session, &native, &cells,
                      {.hand = [](PlayerId) { return BodyHand{first, true}; },
                       .item = [&](SubjectId) { return &item; },
                       .actor = [&](SubjectId aId) { return present && aId == guard.actor ? &actor : nullptr; },
                       .fallWriter = [](ActorLife, PlayerId aOwner) { return aOwner; },
                       .follow = [](const BodyTrack&, bool) {}});
    const auto& corpse = native.Add(fallen, 20, BodyPhase::Dead).sample;
    REQUIRE(bodies.OnRequest(ana, MessageFrom<RequestBodyEdit>({BodyChange::Wake, first, corpse}), 1));
    const auto active = bodies.Snapshot();
    REQUIRE(active.size() == 1);
    REQUIRE(bodies.OnRequest(ana, MessageFrom<RequestBodyEdit>({BodyChange::Rest, first, active.front()}), 1));
    REQUIRE(bodies.LastRest(fallen) != ActionId{});
    const auto& loose = native.Add(bucket, 30).sample;
    REQUIRE(bodies.OnRequest(ana, MessageFrom<RequestBodyEdit>({BodyChange::Place, first, loose}), 1));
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
    FakeCells cells;
    ActorRole player{first, ana, true, false};
    HostBodies bodies(session, &native, &cells,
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

TEST_CASE("Loose motion charges the encoded packets once per viewer, even across a budget retry",
          "[Physics][physics][stream][req:features/physics:R1][req:general/close-enough:R2]")
{
    Session session(world, ana, ana);
    REQUIRE(session.Admit(ana));
    REQUIRE(session.Admit(ben));
    REQUIRE(session.Admit(cy));
    FakeBodies native;
    FakeCells cells;
    Location visitor{SubjectId{0x17}};
    HostBodies bodies(session, &native, &cells,
                      {.hand = [](PlayerId) { return BodyHand{first, true}; },
                       .item = [](SubjectId) -> const LooseItem* { return nullptr; },
                       .follow = [](const BodyTrack&, bool) {},
                       .viewer = [&](PlayerId aPlayer) { return aPlayer == cy ? visitor : Location{hall}; }});
    bodies.WriteSnapshot(ben);
    bodies.WriteSnapshot(cy);
    for (uint64_t i = 1; i <= 3; ++i)
    {
        auto& sample = native.Add({SubjectId{1000 + i}}, 5).sample;
        sample.parts.resize(255);
        sample.tick = 100;
        REQUIRE(bodies.OnRequest(ana, MessageFrom<RequestBodyEdit>({BodyChange::Wake, first, sample}), 100));
    }
    const auto claims = session.Outgoing();
    REQUIRE(claims.size() == 6);
    CHECK(std::ranges::all_of(claims, &Packet::reliable));
    for (auto sample : bodies.Snapshot())
    {
        sample.tick = 150;
        sample.parts.front().position.x = 18;
        REQUIRE(bodies.OnRequest(ana, MessageFrom<RequestBodySample>(Coop::BodyPoint{sample}), 150));
    }
    bodies.Tick(150);
    const auto firstBatch = session.Outgoing();
    REQUIRE(firstBatch.size() == 2);
    uint64_t bytes{};
    for (const auto& packet : firstBatch)
    {
        CHECK(packet.destination == ben);
        CHECK_FALSE(packet.reliable);
        bytes += packet.bytes.size();
    }
    CHECK(bytes <= 16384);
    const auto before = bodies.Traffic();
    CHECK(before.at(ben).sampled.samples == 3);
    CHECK(before.at(ben).budgeted.samples == 3);
    CHECK(before.at(ben).withheld.samples == 1);
    CHECK(before.at(ben).sent.samples == 2);
    CHECK(before.at(ben).sent.bytes == bytes);
    CHECK(before.at(ben).sentParts == 2ULL * 255);
    CHECK(before.at(ben).positionEscapes == 0);
    CHECK(before.at(ben).budgeted.bytes == bytes + before.at(ben).withheld.bytes);
    CHECK(before.at(cy).sampled.bytes == before.at(ben).sampled.bytes);
    CHECK(before.at(cy).budgeted.samples == 0);
    CHECK(before.at(cy).withheld.samples == 0);
    CHECK(before.at(cy).sent.bytes == 0);

    bodies.Tick(151);
    CHECK(session.Outgoing().empty());
    CHECK(bodies.Traffic().at(ben).withheld.samples == 1);
    visitor.cell = hall;
    bodies.Tick(400);
    const auto next = session.Outgoing();
    REQUIRE(next.size() == 3);
    for (const auto& packet : next)
        if (packet.destination == ben)
            bytes += packet.bytes.size();
    const auto after = bodies.Traffic();
    CHECK(after.at(ben).budgeted.samples == 3);
    CHECK(after.at(ben).withheld.samples == 1);
    CHECK(after.at(ben).sent.samples == 3);
    CHECK(after.at(ben).sent.bytes == bytes);
    CHECK(after.at(ben).sampled.bytes == bytes);
    CHECK(after.at(ben).sentParts == 3ULL * 255);
    CHECK(after.at(cy).sent.samples == 2);
    CHECK(after.at(cy).withheld.samples == 1);

    // The last viewer still has one point waiting. A real rest reaches both now and cancels that retry.
    for (auto sample : bodies.Snapshot())
    {
        sample.tick = 410;
        sample.parts.front().position.x = 19.071f;
        REQUIRE(bodies.OnRequest(ana, MessageFrom<RequestBodyEdit>({BodyChange::Rest, first, sample}), 410));
    }
    const auto rests = session.Outgoing();
    REQUIRE(rests.size() == 6);
    CHECK(std::ranges::all_of(rests, &Packet::reliable));
    bodies.Tick(1000);
    CHECK(session.Outgoing().empty());
    CHECK(bodies.Traffic().at(cy).sent.bytes == after.at(cy).sent.bytes);
    bodies.Leave(cy);
    CHECK_FALSE(bodies.Traffic().contains(cy));
}

TEST_CASE("Only the latest guest point competes for another viewer's budget and none echo to its writer",
          "[Physics][physics][stream][req:features/physics:R1][req:general/close-enough:R4]")
{
    Session session(world, ana, ana);
    REQUIRE(session.Admit(ana));
    REQUIRE(session.Admit(ben));
    REQUIRE(session.Admit(cy));
    FakeBodies native;
    FakeCells cells;
    HostBodies bodies(session, &native, &cells,
                      {.hand = [](PlayerId) { return BodyHand{second, true}; },
                       .item = [](SubjectId) -> const LooseItem* { return nullptr; },
                       .follow = [](const BodyTrack&, bool) {}});
    bodies.WriteSnapshot(ben);
    bodies.WriteSnapshot(cy);
    auto sample = native.Add(bucket).sample;
    sample.tick = 100;
    REQUIRE(bodies.OnRequest(ben, MessageFrom<RequestBodyEdit>({BodyChange::Touch, second, sample}), 100));
    REQUIRE(session.Outgoing().size() == 2);
    const auto moving = bodies.Snapshot();
    REQUIRE(moving.size() == 1);
    sample = moving.front();
    for (const float x : {500.f, 300000.125f})
    {
        sample.tick += 50;
        sample.parts.front().position.x = x;
        REQUIRE(bodies.OnRequest(ben, MessageFrom<RequestBodySample>(Coop::BodyPoint{sample}), 200));
    }
    bodies.Tick(200);
    auto packets = session.Outgoing();
    REQUIRE(packets.size() == 1);
    REQUIRE(packets.front().destination == cy);
    REQUIRE_FALSE(packets.front().reliable);
    const auto counts = bodies.Traffic();
    CHECK(counts.at(ben).sampled.samples == 0);
    CHECK(counts.at(cy).sampled.samples == 2);
    CHECK(counts.at(cy).budgeted.samples == 1);
    CHECK(counts.at(cy).sent.bytes == packets.front().bytes.size());
    CHECK(counts.at(cy).sentParts == 1);
    CHECK(counts.at(cy).positionEscapes == 1);
    Session reader(world, cy, ana);
    reader.Bind(ana).Receive(std::move(packets.front().bytes));
    const auto inbox = reader.Drain();
    REQUIRE(inbox.size() == 1);
    REQUIRE(inbox.front().notice);
    const auto* latest = MessageAs<NotifyBodySample>(*inbox.front().notice);
    REQUIRE(latest);
    CHECK(latest->tick == sample.tick);
    REQUIRE(latest->parts.size() == 1);
    CHECK(latest->parts.front().position.x == 300000.125f);
}

TEST_CASE("The host takes no body's step into another room", "[physics][cells][req:features/physics:R1]")
{
    // Two interiors whose positions fall in neighbouring grid squares, then the same two cells outdoors.
    constexpr SubjectId room{0x165a8}, other{0x1605e};
    const bool inside = GENERATE(true, false);
    Session session(world, ana, ana);
    REQUIRE(session.Admit(ana));
    REQUIRE(session.Admit(ben));
    FakeBodies native;
    FakeCells cells;
    cells.spaces = {{room, inside ? 0 : 0x3c}, {other, inside ? 0 : 0x3c}};
    const ActorRole actor{guard, ana, false, false};
    HostBodies bodies(session, &native, &cells,
                      {.hand = [](PlayerId) { return BodyHand{first, true}; },
                       .item = [](SubjectId) { return nullptr; },
                       .actor = [&](SubjectId) { return &actor; },
                       .fallWriter = [](ActorLife, PlayerId aOwner) { return aOwner; },
                       .follow = [](const BodyTrack&, bool) {}});
    auto corpse = native.Add(fallen, 4090, BodyPhase::Dead).sample;
    corpse.root.cell = room;
    REQUIRE(bodies.OnRequest(ana, MessageFrom<RequestBodyEdit>({BodyChange::Wake, first, corpse}), 1));
    auto step = bodies.Snapshot().front();
    step.tick += 16;
    step.root.cell = other;
    step.root.x = 4100;
    for (auto& part : step.parts)
        part.position.x = 4100;
    static_cast<void>(bodies.OnRequest(ana, MessageFrom<RequestBodySample>(Coop::BodyPoint{step}), 17));
    CHECK(bodies.Snapshot().front().root.cell == (inside ? room : other));
    ++step.tick;
    static_cast<void>(bodies.OnRequest(ana, MessageFrom<RequestBodyEdit>({BodyChange::Rest, first, step}), 18));
    CHECK((bodies.LastRest(fallen) == ActionId{}) == inside);
}
