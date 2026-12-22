#include <Messages/PlaybackMessages.h>
#include <fake/RideGames.h>
#include <fake/FakeWorld.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(PlaybackGames, "A lost pose before a reliable rest leaves the actor exactly at rest",
                 "[copy-step][copy-clock][req:general/close-enough:R1]")
{
    auto sample = Start();
    sample.tick = 960;
    sample.place.x = 60;
    host.Movement().Report({sample, {}});
    host.UpdateAt(now);
    const auto late = host.Outgoing();
    REQUIRE(late.size() == 1);
    CHECK_FALSE(late.front().reliable);
    sample.tick = 990;
    sample.place.x = 90;
    host.Movement().Report({sample, {}});
    host.UpdateAt(now);
    auto lost = host.Outgoing();
    REQUIRE(lost.size() == 1);
    CHECK_FALSE(lost.front().reliable);
    sample.tick = 1000;
    sample.place = {hall, 99, 4, 12, 1.2f, -0.2f};
    host.Movement().Change({MotionChange::Rest, sample});
    host.UpdateAt(now);
    auto rest = host.Outgoing();
    REQUIRE(rest.size() == 1);
    REQUIRE(rest.front().reliable);
    guest.Bind(ana).Receive(std::move(rest.front().bytes));
    Frame();
    CHECK(away.positions.at(guard.actor) == sample.place);
    guest.Bind(ana).Receive(late.front().bytes);
    now = 1800;
    Frame();
    REQUIRE(guest.Movement().Current(guard.actor));
    CHECK(guest.Movement().Current(guard.actor)->resting);
    CHECK(away.positions.at(guard.actor) == sample.place);
    CHECK(home.moves.empty());
}

TEST_CASE_METHOD(PlaybackGames,
                 "A copy's capsule collides only when its owner's does: in furniture it is not pushed off",
                 "[copies][copy-step][req:features/movement:R1][req:features/movement:R2]")
{
    auto sample = Start();
    sample.place.x = 90;
    sample.tick = 990;
    host.Movement().Report({sample, {}});
    host.UpdateAt(now);
    auto held = host.Outgoing();
    REQUIRE(held.size() == 1);
    sample.place = {SubjectId{987}, -1200, 1800, 70, 3.1f, 0, true, false};
    sample.tick = 1100;
    host.Movement().Change({MotionChange::Teleport, sample});
    host.UpdateAt(now);
    auto teleport = host.Outgoing();
    REQUIRE(teleport.size() == 1);
    CHECK(teleport.front().reliable);
    guest.Bind(ana).Receive(std::move(teleport.front().bytes));
    Frame();
    CHECK(away.positions.at(guard.actor) == sample.place);
    CHECK(away.moves.back() == TravelStep::Place);
    guest.Bind(ana).Receive(std::move(held.front().bytes));
    Frame();
    CHECK(away.positions.at(guard.actor) == sample.place);
    const auto* current = guest.Movement().Current(guard.actor);
    REQUIRE(current);
    CHECK(current->latest.action != sample.action);
    sample = current->latest;
    // Neither furniture nor an unseen standing actor may receive a capsule step while collision is off.
    for (int i = 0; i < 40; ++i)
    {
        now += 15;
        away.positions.at(guard.actor).x += 20;
        Frame();
        CHECK_FALSE(away.targets.contains(guard.actor));
        CHECK(away.positions.at(guard.actor) == sample.place);
    }
    sample.tick = now;
    sample.place.collides = true;
    host.Movement().Change({MotionChange::Rest, sample});
    Frames(2);
    CHECK(away.positions.at(guard.actor).collides);
    CHECK(away.targets.contains(guard.actor));
}

TEST_CASE_METHOD(PlaybackGames, "A copy whose owner has stood up is not thrown from its seat before it stands itself",
                 "[copies][copy-step][furniture][req:features/movement:R1][req:features/movement:R2]")
{
    auto sample = Start();
    away.sits[guard.actor] = 3;
    sample.place.collides = false;
    sample.tick = now += 15;
    host.Movement().Change({MotionChange::Rest, sample});
    Frames(2);
    REQUIRE_FALSE(away.positions.at(guard.actor).collides);

    away.sits[guard.actor] = 4;
    sample = guest.Movement().Current(guard.actor)->latest;
    sample.place.collides = true;
    sample.tick = now += 15;
    host.Movement().Change({MotionChange::Start, sample});
    for (int i = 0; i < 6; ++i)
    {
        now += 15;
        Frame();
        CHECK(away.throws.empty());
        CHECK_FALSE(away.positions.at(guard.actor).collides);
        CHECK(away.positions.at(guard.actor).x == sample.place.x);
    }

    away.ExitClipEnds(guard.actor);
    Frames(2);
    CHECK(away.positions.at(guard.actor) == sample.place);
    CHECK(away.throws.empty());
}

TEST_CASE_METHOD(RideGames, "A handoff publishes the last pose and a new writer together",
                 "[copy-step][req:general/once:R4][req:general/close-enough:R4]")
{
    const auto start = now;
    auto sample = host.Movement().Current(bay.actor)->latest;
    sample.tick = start - 50;
    sample.place.x = 50;
    home.playback.positions[bay.actor] = sample.place;
    host.Movement().Report({sample, {}});
    host.UpdateAt(now);
    auto held = host.Outgoing();
    std::erase_if(held, [](const auto& packet) { return packet.destination != ben; });
    REQUIRE(held.size() == 1);
    const auto approach = benGame.playback.positions.at(bay.actor);
    REQUIRE(approach != sample.place);
    Drive(benGame);
    const auto* assigned = benGame.game.Movement().Current(bay.actor);
    REQUIRE(assigned);
    CHECK(assigned->writer == ben);
    CHECK(assigned->latest.action != sample.action);
    CHECK(assigned->latest.place == sample.place);
    // The viewer lands on the inherited pose. The driver's live mount package keeps its approach.
    CHECK(cyGame.playback.positions.at(bay.actor) == sample.place);
    CHECK(benGame.playback.positions.at(bay.actor) == approach);
    benGame.game.Bind(ana).Receive(std::move(held.front().bytes));
    auto moving = assigned->latest;
    moving.place.x = 200;
    moving.tick = start + 100;
    benGame.game.Movement().Report({moving, {}});
    benGame.game.UpdateAt(now);
    auto packet = benGame.game.Outgoing();
    REQUIRE(packet.size() == 1);
    CHECK_FALSE(packet.front().reliable);
    host.Bind(ben).Receive(packet.front().bytes);
    const bool missedOpening = GENERATE(false, true);
    now = start + (missedOpening ? 160 : 60);
    Frame(2);
    REQUIRE(host.Movement().Playback() > sample.tick);
    REQUIRE(host.Movement().Current(bay.actor)->latest == moving);
    if (missedOpening)
    {
        // The new writer is authoritative immediately. The host has already displayed the
        // inherited pose for over 100 ms, so the first late stride must not warp it.
        float previous = home.playback.positions.at(bay.actor).x;
        CHECK(previous == sample.place.x);
        for (int i = 0; i < 26; ++i)
        {
            now += 17;
            moving.tick += 17;
            moving.place.x += 17;
            benGame.game.Movement().Report({moving, {}});
            Frame();
            const auto x = home.playback.positions.at(bay.actor).x;
            CHECK(x > previous);
            CHECK(x - previous < 28.f);
            previous = x;
        }
        Frame(2);
        CHECK(host.Movement().Current(bay.actor)->latest == moving);
    }
    CHECK(home.playback.positions.at(bay.actor).x == Approx(static_cast<float>(host.Movement().Playback() - (start - 100))));
    host.Leave(ben);
    host.Bind(ben).Receive(std::move(packet.front().bytes));
    Frame(2);
    const auto* after = host.Movement().Current(bay.actor);
    REQUIRE(after);
    CHECK(after->resting);
    CHECK(after->writer == ana);
    CHECK(after->latest.place == moving.place);
    CHECK(home.playback.positions.at(bay.actor) == moving.place);
}

TEST_CASE_METHOD(PlaybackGames, "The controller is resolved again after the renderer changes during placement",
                 "[copy-step][lifetime][req:features/movement:E1]")
{
    auto sample = Start();
    const auto old = awayActors.actors.at(guard.actor).key;
    away.beforeWrite = [&] { awayActors.Rebuild(guard.actor); };
    sample.tick = 1400;
    sample.place.x = 800;
    host.Movement().Change({MotionChange::Teleport, sample});
    Frames(2);
    CHECK(away.positions.at(guard.actor).x == 0);
    guest.Actors().Changed({old, old});
    Frames(8);
    CHECK(away.positions.at(guard.actor).x == 800);
    host.Actors().RetireNpc(guard);
    Frames(2);
    CHECK_FALSE(guest.Movement().Current(guard.actor));
    CHECK_FALSE(awayActors.actors.contains(guard.actor));
}

TEST_CASE_METHOD(PlaybackGames, "An actor returns through a door after the old cell has let go of the copy's 3D",
                 "[copies][copy-step][req:features/movement:R1]")
{
    auto sample = Start();
    const SubjectId farRoom{987};
    sample.place = {farRoom, 80, 130, 45};
    sample.tick = 1100;
    host.Movement().Change({MotionChange::Teleport, sample});
    Frames(3);
    REQUIRE(away.positions.at(guard.actor).cell == farRoom);
    auto& copy = awayActors.actors.at(guard.actor);
    const auto visible = copy.key;
    copy.key.model = 0;
    copy.key.graph = 0;
    copy.process = false;
    awayActors.changes.push_back({visible, copy.key});
    Frames(3);
    away.moves.clear();
    sample = guest.Movement().Current(guard.actor)->latest;
    sample.place = {hall, 10, 20, 30};
    sample.tick = 1200;
    host.Movement().Change({MotionChange::Teleport, sample});
    Frames(3);
    CHECK(away.positions.at(guard.actor) == sample.place);
    CHECK(away.moves == std::vector{TravelStep::Place});
    const auto unloaded = copy.key;
    awayActors.Rebuild(guard.actor);
    copy.process = true;
    awayActors.changes.push_back({unloaded, copy.key});
    Frames(10);
    CHECK(copy.key.registration == visible.registration);
    CHECK(guest.Actors().Status()->actors.at(guard.actor).ready);
    CHECK(away.positions.at(guard.actor) == sample.place);
}

TEST_CASE_METHOD(RideGames, "A new driver uses its own clock and rejects late samples from either driver",
                 "[copy-step][copy-clock][req:general/once:R4]")
{
    auto initial = host.Movement().Current(bay.actor)->latest;
    initial.tick = 121000;
    initial.place.x = 4;
    host.Movement().Change({MotionChange::Teleport, initial});
    Frame(2);
    REQUIRE(benGame.playback.targets.contains(bay.actor));
    const auto previous = benGame.game.Movement().Current(bay.actor)->latest;
    Drive(benGame);
    const auto assigned = *benGame.game.Movement().Current(bay.actor);
    REQUIRE(assigned.writer == ben);
    CHECK_FALSE(benGame.playback.targets.contains(bay.actor));
    REQUIRE(assigned.latest.place == previous.place);
    auto sample = assigned.latest;
    sample.tick = 1050;
    sample.place.x = 13;
    benGame.game.Movement().Report({sample, {}});
    now = 1200;
    Frame(4);
    CHECK(host.Movement().Current(bay.actor)->latest == sample);
    auto stale = previous;
    ++stale.tick;
    host.Movement().Report({stale, {}});
    auto outOfOrder = sample;
    --outOfOrder.tick;
    outOfOrder.place.x = 3;
    benGame.game.Movement().Report({outOfOrder, {}});
    Frame(4);
    CHECK(host.Movement().Current(bay.actor)->latest == sample);
}

TEST_CASE_METHOD(PlaybackGames, "A seated copy is pickable through its keyframed bodies and stands again",
                 "[copies][dialogue][ai][req:features/movement:E4][req:features/movement:R2]")
{
    auto sample = Start();
    REQUIRE(away.positions.at(guard.actor).collides);
    auto working = Dressed(guard);
    working.state.seated = true;
    working.state.biped = {33, false};
    working.state.furniture = {0x71dfc};
    host.Actors().Report(working);
    sample.place.collides = false;
    sample.tick = 950;
    host.Movement().Change({MotionChange::Rest, sample});
    Frames(6);
    REQUIRE_FALSE(away.positions.at(guard.actor).collides);
    const auto& pose = awayActors.physics.at(guard.actor);
    CHECK(pose.layer == 33);
    CHECK_FALSE(pose.graphsStep);
    CHECK_FALSE(pose.dynamic);
    CHECK(pose.inWorld);
    const auto picked = [&] { return away.positions.at(guard.actor).collides || (pose.inWorld && pose.layer == 33); };
    CHECK(picked());
    awayActors.busyBody = true;
    host.Actors().Report(Dressed(guard));
    Frames(3);
    CHECK(pose.inWorld);
    awayActors.busyBody = false;
    sample = guest.Movement().Current(guard.actor)->latest;
    sample.place.collides = true;
    sample.tick = 1100;
    host.Movement().Change({MotionChange::Teleport, sample});
    Frames(6);
    CHECK(pose.layer == 0);
    CHECK_FALSE(pose.inWorld);
    CHECK(pose.graphsStep);
    CHECK(away.positions.at(guard.actor).collides);
    CHECK(picked());
}

TEST_CASE_METHOD(PlaybackGames, "A seated graph point and a late mill model relay work until the worker stands",
                 "[ai][copies][animation][furniture][req:features/animation:E10][req:features/movement:E4]"
                 "[req:general/same-on-every-game:R1]")
{
    constexpr uint32_t mill = 0x71dfc;
    const bool late = GENERATE(false, true);
    if (!late)
        awayActors.furnitureModels[mill] = 10;
    auto actor = Dressed(guard);
    actor.state.seated = true;
    actor.state.furniture = {mill};
    host.Actors().Report(actor);
    Frames(5);
    REQUIRE(guest.Actors().Status()->actors.at(guard.actor).record.actor.state.furniture.form == mill);
    CHECK(awayActors.linked.contains(guard.actor) == !late);
    Start();
    auto point = Loop();
    point.variables.sit = 3;
    Point(point);
    REQUIRE(away.graphs.at(guard.actor).variables.sit == 3);
    CHECK(away.props.at(guard.actor) == point.props);
    awayActors.furnitureModels[mill] = 11;
    Frames(3);
    REQUIRE(awayActors.linked.at(guard.actor).form == mill);
    CHECK(awayActors.managers.at(guard.actor) == 11);
    const auto seated = awayActors.seatCalls;
    Frames(90);
    CHECK(awayActors.seatCalls == seated);
    auto event = Event(66);
    event.variables.sit = 3;
    auto step = StepAt(975);
    step.picks = {{61, 1}};
    home.Emit(source, {point.next, {event, step}});
    now += 250;
    Frames(6);
    CHECK(away.picks == step.picks);
    CHECK(awayActors.delivered[mill] == std::vector<uint16_t>{66});
    host.Actors().Report(Dressed(guard));
    Frames(5);
    REQUIRE_FALSE(awayActors.linked.contains(guard.actor));
    point.next.operation += 2;
    ++point.next.update;
    home.Emit(source, {point.next, {Event(67), StepAt(1100)}});
    now += 250;
    Frames(6);
    REQUIRE(away.events.size() == 2);
    CHECK(away.events.back().first == 67);
    CHECK(awayActors.delivered[mill] == std::vector<uint16_t>{66});
}

TEST_CASE("A script-placed mill links to its local twin and a reused form cannot inherit that seat",
          "[ai][animation][objects][req:features/animation:E10][req:general/same-on-every-game:R1]")
{
    FakeWorld worldPort, replica;
    PlaybackGames games(nullptr, nullptr, &worldPort, &replica);
    constexpr uint32_t mill = 0xff000a51;
    auto& made = worldPort.Put(mill, ObjectKind::Activator);
    games.host.Objects().Inputs()->Created(made.address);
    games.Frames(10);
    REQUIRE(replica.births.size() == 1);
    const auto twin = replica.births.front();
    REQUIRE(twin != mill);
    games.awayActors.furnitureModels[twin] = 23;
    auto worker = Dressed({});
    worker.state.seated = true;
    worker.state.furniture = {mill};
    games.homeActors.population = std::vector<NpcObservation>{{0x13486, 71, worker}};
    games.now += 250;
    games.Frames(12);
    constexpr SubjectId id{0x13486};
    CHECK(games.awayActors.linked.at(id) == replica.At(twin).address);
    made.address.handle += 1;
    games.host.Objects().Inputs()->Created(made.address);
    games.Frames(8);
    REQUIRE(replica.births.size() == 2);
    games.awayActors.furnitureModels[replica.births.back()] = 24;
    games.Frames(6);
    CHECK_FALSE(games.awayActors.linked.contains(id));
}

TEST_CASE_METHOD(PlaybackGames, "Seat work follows changes to the copy, the furniture and the target biped",
                 "[copies][ai][req:features/animation:E10][req:features/movement:E4]")
{
    constexpr uint32_t mill = 0x71dfc;
    auto actor = Dressed(guard);
    actor.state.seated = true;
    actor.state.furniture = {mill};
    actor.state.biped = {33, false};
    awayActors.furnitureModels[mill] = 1;
    host.Actors().Report(actor);
    Frames(10);
    REQUIRE(awayActors.managers.at(guard.actor) == 1);
    auto& copy = awayActors.actors.at(guard.actor);
    const auto before = awayActors.seatCalls;
    actor.state.health.current -= 1.f;
    host.Actors().Report(actor);
    Frames(60);
    CHECK(awayActors.seatCalls == before);

    SECTION("The worker's replacement graph needs its own link")
    {
        const auto old = copy.key;
        awayActors.Rebuild(guard.actor);
        awayActors.changes.push_back({old, copy.key});
    }
    SECTION("The mill lost its model")
    {
        awayActors.furnitureModels.erase(mill);
        Frames(60);
        CHECK_FALSE(awayActors.linked.contains(guard.actor));
        CHECK(awayActors.seatCalls == before + 1);
        awayActors.furnitureModels[mill] = 2;
    }
    SECTION("The biped changes with neither model replaced")
    {
        actor.state.biped.layer = 8;
        host.Actors().Report(actor);
    }
    const auto dirty = awayActors.seatCalls;
    Frames(60);
    CHECK(awayActors.seatCalls == dirty + 1);
    CHECK(awayActors.managers.at(guard.actor) == awayActors.furnitureModels.at(mill));
    CHECK(awayActors.physics.at(guard.actor).layer == actor.state.biped.layer);
}

TEST_CASE_METHOD(PlaybackGames, "An interrupted seat yields to the ragdoll and waits for the living worker to rise",
                 "[copies][ai][req:features/movement:E4][req:features/movement:R2]")
{
    constexpr uint32_t mill = 0x71dfc;
    auto actor = Dressed(guard);
    actor.state.seated = true;
    actor.state.furniture = {mill};
    actor.state.biped = {33, false};
    awayActors.furnitureModels[mill] = 1;
    host.Actors().Report(actor);
    Frames(8);
    REQUIRE(awayActors.linked.contains(guard.actor));
    auto& pose = awayActors.physics.at(guard.actor);
    REQUIRE_FALSE(pose.graphsStep);

    // The ragdoll took the worker before the next report. The old dependent must let go.
    pose.layer = 32; // KnockExplosion (39895) or KillImpl (37896).
    pose.dynamic = true;
    SECTION("A direct death in the chair leaves the native body alone")
    {
        awayActors.actors.at(guard.actor).state.dead = true;
        actor.state.dead = true;
        actor.state.health.current = 0;
        host.Actors().Report(actor);
        Frames(12);
        REQUIRE(guest.Actors().Status()->actors.at(guard.actor).record.actor.state.dead);
        CHECK_FALSE(awayActors.linked.contains(guard.actor));
        CHECK(pose.layer == 32);
        CHECK(pose.dynamic);
        CHECK(pose.inWorld);
        CHECK(pose.graphsStep);
    }
    SECTION("A knockdown releases the chair until the worker is standing")
    {
        awayActors.knocked = true;
        Frames(5);
        CHECK_FALSE(awayActors.linked.contains(guard.actor));
        CHECK(pose.dynamic);
        CHECK(pose.inWorld);
        CHECK(pose.graphsStep);
        const auto yielded = awayActors.seatCalls;
        Frames(30);
        CHECK(awayActors.seatCalls == yielded);

        SECTION("The worker gets up with the owner's standing collision setting")
        {
            auto standing = Dressed(guard);
            standing.state.biped = {8, true};
            host.Actors().Report(standing);
            Frames(6);
            CHECK(pose.dynamic);
            CHECK(pose.layer == 32);
            awayActors.knocked = false;
            Frames(6);
            CHECK_FALSE(pose.dynamic);
            CHECK(pose.layer == 8);
            CHECK(pose.inWorld);
            CHECK(pose.graphsStep);
        }
        SECTION("The knocked worker dies before getting up")
        {
            actor.state.dead = true;
            actor.state.health.current = 0;
            host.Actors().Report(actor);
            Frames(6);
            REQUIRE(awayActors.actors.at(guard.actor).state.dead);
            awayActors.knocked = false;
            Frames(30);
            CHECK(pose.layer == 32);
            CHECK(pose.dynamic);
            CHECK(pose.inWorld);
            CHECK(pose.graphsStep);
            CHECK_FALSE(awayActors.linked.contains(guard.actor));
        }
    }
}

TEST_CASE_METHOD(PlaybackGames, "A jump outranks stale samples and snapshots without losing a queued gesture",
                 "[travel][copy-step][req:features/movement:R1][req:general/close-enough:R6]")
{
    const bool crossCell = GENERATE(false, true);
    auto jump = Start();
    const auto old = *guest.Movement().Current(guard.actor);
    const auto point = Loop();
    Point(point);
    jump.tick = now;
    jump.place = {crossCell ? SubjectId{987} : hall, 1500, 20};
    host.Movement().Change({MotionChange::Teleport, jump});
    Frame();
    REQUIRE(away.positions.at(guard.actor) == jump.place);
    const auto placed = *guest.Movement().Current(guard.actor);
    REQUIRE(placed.latest.action > old.latest.action);

    Session wire(world, ana, ana);
    REQUIRE(wire.Admit(ana));
    REQUIRE(wire.Admit(ben));
    HostOutput out(wire);
    auto late = old.latest;
    late.tick = now - 80;
    late.place.x = -30;
    out.RelayPose(MessageFrom<NotifyActorSample>(late));
    late.tick = now - 40;
    late.place.x = 0;
    out.RelayPose(MessageFrom<NotifyActorSample>(late));
    out.SendTo(ben, MessageFrom<NotifyMotionState>(old));
    for (auto& packet : wire.Outgoing())
        guest.Bind(ana).Receive(std::move(packet.bytes));
    home.Emit(source, {point.next, {Event(43), StepAt(now - 40)}});
    for (int i = 0; i < 40; ++i)
    {
        now += 16;
        Frame();
        CHECK(guest.Movement().Current(guard.actor)->latest == placed.latest);
        CHECK(away.positions.at(guard.actor) == jump.place);
    }
    REQUIRE(away.events.size() == 1);
    CHECK(away.events.front().first == 43);
}

TEST_CASE_METHOD(RideGames, "The first due stride after handoff starts from the inherited position",
                 "[copy-step][req:general/close-enough:R2]")
{
    const Location before{hall, 900, 700};
    home.playback.positions[bay.actor] = before;
    auto initial = host.Movement().Current(bay.actor)->latest;
    initial.tick = 900;
    initial.place = before;
    host.Movement().Change({MotionChange::Teleport, initial});
    Frame(2);
    Drive(benGame);
    REQUIRE(home.playback.positions.at(bay.actor) == before);
    auto sample = benGame.game.Movement().Current(bay.actor)->latest;
    sample.place.x = 950;
    // The echo arrives on the second drain. Jitter control can leave playback a tick behind.
    sample.tick = host.Movement().Playback() + 2;
    benGame.game.Movement().Report({sample, {}});
    Frame(); // The host accepts the request. Playback receives its echo on the next drain.
    CHECK(home.playback.positions.at(bay.actor) == before);
    Frame();
    REQUIRE(host.Movement().Current(bay.actor)->latest == sample);
    if (host.Movement().Playback() < sample.tick)
    {
        const float between = home.playback.positions.at(bay.actor).x;
        CHECK(between > before.x);
        CHECK(between < sample.place.x);
        Frame();
    }
    REQUIRE(host.Movement().Playback() == sample.tick);
    CHECK(home.playback.positions.at(bay.actor) == sample.place);
}

TEST_CASE_METHOD(PlaybackGames, "An arrival receives the guest's newest jumping position, cell and writer tick",
                 "[travel][copy-step][req:general/arriving-later:R6][req:features/movement:R1]")
{
    guest.Actors().Report(Dressed(second));
    guest.Movement().Change({MotionChange::Start, {second, {}, 900, {hall, 50}}});
    Frames(6);
    auto jump = guest.Movement().Current(second.actor)->latest;
    jump.tick = now + 5;
    jump.place = {SubjectId{987}, 1500, 20};
    guest.Movement().Change({MotionChange::Teleport, jump});
    Frames(3);
    const auto latest = host.Movement().Current(second.actor)->latest;
    REQUIRE(latest.tick == jump.tick);
    REQUIRE(latest.place == jump.place);

    FakeInventory items;
    FakeCopies copies;
    FakePlayback playback{copies};
    Game late(world, cy, ana, third, {.inventory = items, .copies = &copies, .movement = &playback});
    REQUIRE(host.Join(cy, {third}));
    for (auto& packet : host.Outgoing())
        if (packet.destination == cy)
            late.Bind(ana).Receive(std::move(packet.bytes));
    for (int i = 0; i < 16; ++i)
    {
        late.UpdateAt(now);
        late.BetweenFrames();
        REQUIRE(late.Movement().Current(second.actor));
        CHECK(late.Movement().Current(second.actor)->latest == latest);
        if (copies.visible.contains(second.actor))
            CHECK(playback.positions.at(second.actor) == jump.place);
        now += 16;
    }
    CHECK(copies.visible.contains(second.actor));
}
