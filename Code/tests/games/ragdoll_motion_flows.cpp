#include <Messages/BodyMessages.h>
#include <cmath>
#include <core/rules/NpcSubject.h>
#include <fake/BodyGames.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("The first of graph replay and body motion to knock or raise a copy does it once",
          "[physics][animation][knock][req:features/physics:E8][req:features/animation:R3][req:general/once:R1]")
{
    const bool graphKnocks = GENERATE(true, false);
    const bool graphRaises = GENERATE(true, false);
    BodyGames games(true, true, true);
    auto& home = games.home;
    auto& away = games.away;
    home.playback.local[guard.actor] = source;
    away.playback.eventNames = {{40, GraphEvent::Ragdoll}, {41, GraphEvent::GetUpBegin}};
    games.host.Actors().Report(Dressed(guard));
    games.Frame(8);
    away.native.Add(fallen, 10, BodyPhase::Standing);
    const auto point = Loop(1, games.now - 100);
    home.playback.captured = point;
    home.playback.Emit(source, point);
    games.Frame(4);
    REQUIRE(away.playback.restores.size() == 1);

    auto cursor = point.next;
    const auto event = [&](uint16_t aEvent) {
        home.playback.Emit(source, {cursor, {Event(aEvent), StepAt(games.now - 80)}});
        cursor.operation += 2;
        ++cursor.update;
        games.Frame(6);
        REQUIRE_FALSE(away.playback.events.empty());
        REQUIRE(away.playback.events.back().first == aEvent);
    };
    if (graphKnocks)
        event(40);
    home.native.Add(fallen, 15, BodyPhase::Down).awake = true;
    games.Frame(6);
    REQUIRE(away.Track(fallen).latest.phase == BodyPhase::Down);
    REQUIRE(away.native.At(fallen).sample.phase == BodyPhase::Down);
    if (!graphKnocks)
        event(40);

    if (graphRaises)
        event(41);
    home.native.At(fallen).sample.phase = BodyPhase::Rising;
    games.Frame(6);
    REQUIRE(away.Track(fallen).latest.phase == BodyPhase::Rising);
    REQUIRE(away.native.At(fallen).sample.phase == BodyPhase::Rising);
    if (!graphRaises)
        event(41);
    CHECK(std::ranges::count(away.playback.bodyChanges, GraphEvent::Ragdoll) == (graphKnocks ? 1 : 0));
    CHECK(std::ranges::count(away.playback.bodyChanges, GraphEvent::GetUpBegin) == (graphRaises ? 1 : 0));
    CHECK(std::ranges::count(away.native.writes, KnockStep::Knock, &BodyCommand::knock) == (graphKnocks ? 0 : 1));
    CHECK(std::ranges::count(away.native.writes, KnockStep::Rise, &BodyCommand::knock) == (graphRaises ? 0 : 1));
    CHECK(away.native.Count(BodyWrite::Steer) > 0);
}

TEST_CASE_METHOD(BodyGames, "A living knockdown rests reliably through packet loss until the owner's get-up",
                 "[physics][knock-rest][req:features/physics:E14][req:features/physics:E8]"
                 "[req:general/close-enough:R1]")
{
    Fall(false);
    dropMotion = true;
    home.native.Move(fallen, 231);
    auto& head = home.native.At(fallen).sample.parts.back();
    head.position.z = 5;
    head.rotation = {0, 0, 1, 0};
    Frame(50);
    CHECK(lost > 0);
    const auto down = away.Track(fallen);
    REQUIRE(down.resting);
    REQUIRE(down.latest.phase == BodyPhase::Down);
    CHECK(down.latest.parts == home.native.At(fallen).sample.parts);
    auto& copy = away.native.At(fallen);
    CHECK(copy.sample.parts == down.latest.parts);
    CHECK_FALSE(copy.awake);
    away.native.Move(fallen, 235);
    away.native.writes.clear();
    Frame(24);
    CHECK(copy.sample.parts.front().position.x == Approx(231).margin(0.5));
    CHECK_FALSE(copy.awake);
    CHECK(std::ranges::count(away.native.writes, KnockStep::Hold, &BodyCommand::knock) == 24);
    CHECK(away.native.Count(BodyWrite::Place) == 0);
    CHECK_FALSE(away.actors.actors.at(guard.actor).state.dead);

    dropMotion = false;
    home.native.At(fallen).sample.phase = BodyPhase::Rising;
    Frame(5);
    REQUIRE(copy.sample.phase == BodyPhase::Rising);
    head.position.z = 48;
    Frame(11);
    CHECK(copy.sample.parts.back().position.z > 45);
    CHECK(std::ranges::count(away.native.writes, KnockStep::Rise, &BodyCommand::knock) == 1);
    home.native.Add(fallen, 231, BodyPhase::Standing);
    away.native.Add(fallen, 231, BodyPhase::Standing);
    Frame(6);
    CHECK_FALSE(away.game.Physics().Current(fallen));
}

TEST_CASE_METHOD(BodyGames, "A knocked copy never gets up by itself before its owner",
                 "[physics][knock-hold][req:features/physics:E14][req:features/physics:E8]")
{
    // shout-disintegrates-lying-host: the knock update ran twice before the next body frame, the second unheld.
    away.native.knockUpdates = GENERATE(1, 2);
    const bool unread = GENERATE(false, true);
    Fall(false);
    if (unread)
    {
        away.native.unloaded.insert(fallen); // A frame without a read of the copy's ragdoll.
        Frame(2);
        away.native.unloaded.erase(fallen);
    }
    Frame(6);
    CHECK(away.native.selfRaised == 0);
    CHECK(away.native.At(fallen).sample.phase == BodyPhase::Down);
    home.native.At(fallen).sample.phase = BodyPhase::Rising;
    Frame(5);
    CHECK(away.native.At(fallen).sample.phase == BodyPhase::Rising);
    CHECK(away.native.selfRaised == 0);
    CHECK(std::ranges::count(away.native.writes, KnockStep::Rise, &BodyCommand::knock) == 1);
}

TEST_CASE("A copy its owner's graph event knocks stays down until the owner's body tells of the rise",
          "[physics][animation][knock-hold][req:features/physics:E14][req:features/physics:E8]")
{
    BodyGames games(true, true, true);
    auto& home = games.home;
    auto& away = games.away;
    home.playback.local[guard.actor] = source;
    away.playback.eventNames = {{40, GraphEvent::Ragdoll}};
    away.native.knockUpdates = GENERATE(1, 2);
    games.host.Actors().Report(Dressed(guard));
    games.Frame(8);
    away.native.Add(fallen, 10, BodyPhase::Standing);
    const auto point = Loop(1, games.now - 100);
    home.playback.captured = point;
    home.playback.Emit(source, point);
    games.Frame(4);
    REQUIRE(away.playback.restores.size() == 1);
    home.playback.Emit(source, {point.next, {Event(40), StepAt(games.now - 80)}});
    games.Frame(6); // The owner's lying body has not arrived yet.
    REQUIRE(std::ranges::count(away.playback.bodyChanges, GraphEvent::Ragdoll) == 1);
    CHECK(away.native.At(fallen).sample.phase == BodyPhase::Down);
    home.native.Add(fallen, 15, BodyPhase::Down).awake = true;
    games.Frame(8);
    CHECK(away.native.At(fallen).sample.phase == BodyPhase::Down);
    CHECK(away.native.selfRaised == 0);
    home.native.At(fallen).sample.phase = BodyPhase::Rising;
    games.Frame(6);
    CHECK(away.native.At(fallen).sample.phase == BodyPhase::Rising);
    CHECK(away.native.selfRaised == 0);
}

TEST_CASE("A copy knocked by a graph event alone gets up when its owner's body never comes",
          "[physics][animation][knock-hold][req:features/physics:E14]")
{
    BodyGames games(true, true, true);
    auto& home = games.home;
    auto& away = games.away;
    home.playback.local[guard.actor] = source;
    away.playback.eventNames = {{40, GraphEvent::Ragdoll}};
    away.native.knockUpdates = 1;
    games.host.Actors().Report(Dressed(guard));
    games.Frame(8);
    away.native.Add(fallen, 10, BodyPhase::Standing);
    const auto point = Loop(1, games.now - 100);
    home.playback.captured = point;
    home.playback.Emit(source, point);
    games.Frame(4);
    home.playback.Emit(source, {point.next, {Event(40), StepAt(games.now - 80)}});
    games.Frame(30); // The owner loads: no get-up event and no lying body.
    REQUIRE(std::ranges::count(away.playback.bodyChanges, GraphEvent::Ragdoll) == 1);
    CHECK(away.native.At(fallen).sample.phase == BodyPhase::Down);
    games.Frame(40);
    CHECK(away.native.selfRaised == 1);
    CHECK(away.native.At(fallen).sample.phase == BodyPhase::Rising);
}

TEST_CASE_METHOD(BodyGames, "A copy knocked in this game alone gets up by itself",
                 "[physics][knock-hold][req:features/physics:E14]")
{
    host.Actors().Report(Dressed(guard));
    Frame(6);
    home.native.Add(fallen, 12, BodyPhase::Standing);
    away.native.Add(fallen, 12, BodyPhase::Standing);
    away.native.knockUpdates = 1;
    away.native.KnockHere(fallen);
    Frame(4);
    CHECK(away.native.selfRaised == 1);
    CHECK(away.native.At(fallen).sample.phase == BodyPhase::Rising);
}

TEST_CASE_METHOD(BodyGames, "A thrown player lies down on the other game until its owner rises, never placed asleep",
                 "[physics][knock-rest][req:features/physics:E8]")
{
    // fus-ro-dah-guest-hits-host: a living ragdoll has many parts but is not a jointed group (the dead, loose groups).
    const BodyId thrown{away.body.actor, away.body.life};
    away.game.Actors().Report(Dressed(away.body));
    Frame(6);
    away.native.Add(thrown, 150, BodyPhase::Down).awake = true;
    home.native.Add(thrown, 12, BodyPhase::Standing);
    Frame(6);
    away.native.Move(thrown, 180);
    Frame(40);
    REQUIRE(home.Track(thrown).resting);
    REQUIRE(home.Track(thrown).latest.phase == BodyPhase::Down);
    auto& copy = home.native.At(thrown);
    CHECK(copy.sample.phase == BodyPhase::Down);
    // A neighbour's wake leaves the copy asleep a little off the owner's rest: held there, never placed asleep.
    copy.sample.parts.back().rotation = {std::sin(0.02f), 0, 0, std::cos(0.02f)};
    copy.awake = false;
    home.native.writes.clear();
    Frame(24);
    CHECK(home.native.Count(BodyWrite::PlaceAsleep) == 0);
    CHECK(std::ranges::count(home.native.writes, KnockStep::Hold, &BodyCommand::knock) == 24);
    CHECK(copy.sample.phase == BodyPhase::Down);
    away.native.At(thrown).sample.phase = BodyPhase::Rising;
    Frame(5);
    CHECK(copy.sample.phase == BodyPhase::Rising);
    CHECK(std::ranges::count(home.native.writes, KnockStep::Rise, &BodyCommand::knock) == 1);
}

TEST_CASE_METHOD(BodyGames, "A delayed bone map takes the complete falling pose without a limb jumping ahead",
                 "[physics][ragdoll-start][req:features/physics:R1][req:features/physics:E10]")
{
    auto npc = Dressed(guard);
    npc.state.dead = true;
    host.Actors().Report(npc);
    Frame(6);
    auto& source = home.native.Add(fallen, 20, BodyPhase::Dead);
    auto& copy = away.native.Add(fallen, 0, BodyPhase::Standing);
    Frame(6);
    CHECK(away.native.writes.empty());
    away.native.Add(fallen, 0, BodyPhase::Dead);
    copy.sample.parts.pop_back();
    Frame(3);
    CHECK(away.native.writes.empty());
    copy.sample.parts.push_back({{0, 0, 10}});
    away.native.graphPaused = true;
    const auto beforeGraph = copy.sample.parts;
    Frame(3);
    REQUIRE(away.native.Count(BodyWrite::Steer) > 0);
    CHECK(copy.sample.parts == beforeGraph);
    away.native.graphPaused = false;
    source.sample.parts.back().position.z = 19;
    for (int i = 0; i < 16; ++i)
    {
        const auto last = copy.sample.parts;
        Frame();
        for (size_t n = 0; n < last.size(); ++n)
        {
            CHECK(copy.sample.parts[n].position.x >= last[n].position.x);
            CHECK(copy.sample.parts[n].position.x - last[n].position.x < 8);
        }
    }
    CHECK(away.native.Count(BodyWrite::Place) == 0);
    CHECK(away.native.Count(BodyWrite::Steer) > 0);
    CHECK(copy.sample.parts.back().position.z == Approx(19).margin(0.1));
    Frame(30);
    REQUIRE(away.Track(fallen).resting);
    CHECK(copy.sample.parts == source.sample.parts);
    CHECK_FALSE(copy.awake);
    away.native.writes.clear();
    Frame(70);
    CHECK(away.native.writes.empty());
}

TEST_CASE_METHOD(BodyGames, "A quiet guest ragdoll cannot age the playback clock or strand the next fall",
                 "[physics][ragdoll][clock][req:features/physics:R1]")
{
    const BodyId body{second.actor, second.life};
    away.game.Actors().Report(Dressed(second));
    Frame(6);
    away.native.Add(body, 30, BodyPhase::Down);
    home.native.Add(body, 20, BodyPhase::Standing);
    Frame(9);
    const auto moving = home.Track(body);
    REQUIRE_FALSE(moving.resting);
    SECTION("The last confirmed bones survive a stalled writer")
    {
        left = true;
        Frame(68);
        REQUIRE(home.Track(body).resting);
        CHECK(home.Track(body).latest.parts == moving.latest.parts);
        left = false;
        Frame(6);
    }
    SECTION("Old motion after the rest misses the clock entirely")
    {
        Frame(64);
        REQUIRE(home.Track(body).resting);
        auto stale = moving.latest;
        ++stale.tick;
        stale.parts.front().position.x += 999;
        Session sender(world, ben, ana);
        sender.SendPose(MessageFrom<RequestBodySample>(Coop::BodyPoint{stale}));
        for (auto& packet : sender.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        // Receive the guest's sample one frame later, then drain the local
        // relay on the next frame. The clock keeps that lateness for 3 s.
        constexpr uint64_t frame = 33;
        constexpr uint64_t buffer = 60;
        auto delay = now - frame - host.Movement().Playback();
        REQUIRE(delay <= buffer + 2 * frame);
        for (int i = 0; i < 80; ++i)
        {
            const auto time = now;
            Frame();
            const auto next = time - host.Movement().Playback();
            CHECK(next <= delay);
            delay = next;
        }
        CHECK(delay == buffer);
        CHECK(home.Track(body).latest.parts == moving.latest.parts);
    }
    for (int i = 1; i <= 35; ++i)
    {
        away.native.Move(body, 30 + 3.f * static_cast<float>(i));
        Frame();
    }
    CHECK(home.Track(body).writer == ben);
    CHECK_FALSE(home.Track(body).resting);
    CHECK(home.Track(body).latest.action > moving.latest.action);
    CHECK(home.native.At(body).sample.parts.back().position.x > 90);
}

TEST_CASE_METHOD(BodyGames, "A third player can move a previously dragged NPC and the host can wake it again",
                 "[physics][corpse-drag][mover][corpse-rest][ragdoll-part][req:features/physics:R1]"
                 "[req:features/physics:E11]")
{
    Fall(true);
    Frame(40);
    const auto drag = [&](BodyGame& who, float x) {
        auto& hand = who.native.At(fallen);
        const auto before = who.native.Count(BodyWrite::PlaceAsleep);
        hand.held = true;
        Frame(6);
        REQUIRE(home.Track(fallen).dragger == who.body);
        who.native.Move(fallen, x);
        hand.sample.parts.back().position.z += 7;
        Frame(43);
        CHECK_FALSE(home.Track(fallen).resting);
        CHECK(home.Track(fallen).latest.parts == hand.sample.parts);
        CHECK(hand.held);
        CHECK(who.native.groups.at(fallen) == BodyGroup::Moving);
        CHECK(who.native.Count(BodyWrite::PlaceAsleep) == before);
        hand.held = false;
        Frame(48);
        REQUIRE(home.Track(fallen).resting);
        CHECK(home.native.At(fallen).sample.parts == hand.sample.parts);
    };
    drag(away, 310);
    observer.native.Add(fallen, 15, BodyPhase::Dead);
    JoinObserver();
    Frame(6);
    REQUIRE(observer.native.At(fallen).sample.parts == home.Track(fallen).latest.parts);
    drag(observer, 480);
    CHECK(away.native.At(fallen).sample.parts == home.Track(fallen).latest.parts);
    drag(away, 330);
    CHECK(observer.native.At(fallen).sample.parts == home.Track(fallen).latest.parts);
    home.native.Move(fallen, 700);
    Frame(7);
    CHECK_FALSE(observer.Track(fallen).resting);
    Frame(43);
    for (auto* game : {&away, &observer})
    {
        CHECK(game->Track(fallen).resting);
        CHECK(game->native.At(fallen).sample.parts == home.native.At(fallen).sample.parts);
        CHECK(game->native.At(fallen).sample.parts.front().position.x == 700);
    }
}

TEST_CASE_METHOD(BodyGames, "An obsolete drag request cannot release a later grip, but a timeout must",
                 "[physics][corpse-drag][req:features/physics:R1][req:general/own-game-first:R4]")
{
    Fall(true);
    Frame(42);
    const auto before = away.Track(fallen).latest;
    auto& hand = away.native.At(fallen);
    hand.held = true;
    Frame(6);
    REQUIRE(home.Track(fallen).dragger == second);
    const auto grant = home.Track(fallen).latest.action;
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestBodyEdit>({BodyChange::Drag, second, before}));
    for (auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    Frame(5);
    CHECK(away.Track(fallen).latest.action == grant);
    CHECK(hand.held);
    CHECK(away.native.releases == 0);
    away.native.Move(fallen, 300);
    Frame(7);
    left = true;
    Frame(70);
    REQUIRE(home.Track(fallen).resting);
    left = false;
    Frame(8);
    CHECK(away.native.releases == 1);
    CHECK_FALSE(hand.held);
    CHECK(away.Track(fallen).resting);
    CHECK(away.Track(fallen).latest.parts.front().position.x == 300);
}

TEST_CASE_METHOD(BodyGames, "A host killed again falls on the new life after the guest dragged the old one",
                 "[physics][corpse-drag][req:party/between-players:R6][req:features/physics:R1]")
{
    const auto die = [&](ActorLife life, float x) {
        host.SetPlayer(ana, {life, false});
        auto record = Dressed(life);
        record.state.dead = true;
        record.state.health.current = 0;
        host.Actors().Report(record);
        Frame(6);
        const BodyId id{life.actor, life.life};
        home.native.Add(id, x, BodyPhase::Dead);
        away.native.Add(id, 10, BodyPhase::Dead);
        Frame(43);
        REQUIRE(away.Track(id).resting);
        return id;
    };
    const auto old = die(first, 190);
    away.native.At(old).held = true;
    Frame(7);
    REQUIRE(home.Track(old).dragger == second);
    away.native.Move(old, 305);
    Frame(8);
    auto stale = away.Track(old).latest;
    away.native.At(old).held = false;
    Frame(45);
    REQUIRE(home.Track(old).resting);
    CHECK(home.native.At(old).sample.parts.front().position.x == 305);
    home.native.scene.reads.erase(old);
    away.native.scene.reads.erase(old);
    const ActorLife next{first.actor, LifeId{91}};
    host.SetPlayer(ana, {next});
    host.Actors().Report(Dressed(next));
    Frame(8);
    REQUIRE_FALSE(away.game.Physics().Current(old));
    const auto fresh = die(next, 716);
    stale.tick = now;
    Session sender(world, ben, ana);
    sender.SendPose(MessageFrom<RequestBodySample>(Coop::BodyPoint{stale}));
    sender.Send(MessageFrom<RequestBodyEdit>({BodyChange::Drag, second, stale}));
    for (auto& packet : sender.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    Frame(6);
    for (auto* game : {&home, &away})
    {
        CHECK_FALSE(game->game.Physics().Current(old));
        CHECK(game->Track(fresh).dragger == ActorLife{});
        CHECK(game->native.At(fresh).sample.parts.front().position.x == 716);
        REQUIRE(game->game.Movement().Current(next.actor));
        CHECK(game->game.Movement().Current(next.actor)->latest.body == next);
    }
}

TEST_CASE("A hard knock hands the whole NPC to its bones without lifting or turning the controller",
          "[physics][knock-rest][req:features/physics:E8][req:features/physics:R1]")
{
    BodyGames games(false, true);
    auto& host = games.host;
    auto& viewer = games.away;
    host.Actors().Report(Dressed(guard));
    games.Frame(8);
    host.Movement().Change({MotionChange::Start, {guard, {}, games.now, {hall, 10, 0, 0, 0.3f}}});
    games.Frame(8);
    REQUIRE(viewer.playback.positions.contains(guard.actor));
    const auto feet = viewer.playback.positions.at(guard.actor);
    viewer.native.Add(fallen, 10, BodyPhase::Standing);
    auto& own = games.home.native.Add(fallen, 17, BodyPhase::Down);
    own.sample.root.z = 65;
    own.sample.root.yaw = 2;
    games.Frame(6);
    REQUIRE(viewer.native.At(fallen).sample.phase == BodyPhase::Down);
    viewer.playback.moves.clear();
    for (int i = 1; i <= 20; ++i)
    {
        games.home.native.Move(fallen, 17.f + 4.f * static_cast<float>(i));
        games.Frame();
        CHECK(viewer.playback.positions.at(guard.actor) == feet);
        CHECK_FALSE(viewer.playback.targets.contains(guard.actor));
    }
    games.Frame(45);
    CHECK(viewer.playback.moves.empty());
    CHECK(viewer.playback.falls.empty());
    CHECK(viewer.native.At(fallen).sample.parts.back().position.x == Approx(97).margin(0.5));
    CHECK(viewer.native.At(fallen).sample.phase == BodyPhase::Down);
}

TEST_CASE_METHOD(BodyGames, "A dead guest supplies its own head and pelvis to both games and both stop writing",
                 "[physics][death][req:features/physics:R1][req:features/physics:E11]")
{
    JoinObserver();
    Frame(7);
    host.SetPlayer(ben, {second, false});
    auto victim = Dressed(second);
    victim.state.dead = true;
    victim.state.health.current = 0;
    away.game.Actors().Report(victim);
    Frame(7);
    const BodyId corpse{second.actor, second.life};
    for (auto* game : {&home, &observer})
        game->native.Add(corpse, 40, BodyPhase::Dead);
    auto& source = away.native.Add(corpse, 66, BodyPhase::Dead);
    Frame(7);
    REQUIRE(home.Track(corpse).writer == ben);
    for (int i = 0; i < 20; ++i)
    {
        away.native.Move(corpse, 66.f + 4.f * static_cast<float>(i));
        source.sample.parts.back().position.z = 45.f - static_cast<float>(i);
        Frame();
    }
    Frame(49);
    for (auto* game : {&home, &observer})
    {
        REQUIRE(game->actors.actors.at(second.actor).state.dead);
        CHECK(game->native.Count(BodyWrite::Steer) > 0);
        CHECK(game->Track(corpse).resting);
        CHECK(game->native.At(corpse).sample.parts == source.sample.parts);
        CHECK_FALSE(game->native.At(corpse).awake);
        game->native.writes.clear();
    }
    Frame(70);
    CHECK(home.native.writes.empty());
    CHECK(observer.native.writes.empty());
}

namespace
{
// The host kills a resident that flies 50 units a frame, as ragdoll-lies-as-host's bandit does.
struct KilledInFlight : BodyGames
{
    static constexpr uint32_t kForm = 0x13486;
    static constexpr float kStep = 50;
    BodyId id{NpcSubject(kForm)};
    float x{};

    KilledInFlight()
    {
        away.native.dying = &away.actors.actors;
        home.actors.population = std::vector<NpcObservation>{{kForm, 31, Dressed({})}};
        Frame(12);
        id.life = host.Actors().Status()->actors.at(id.subject).record.actor.body.life;
        REQUIRE(away.actors.actors.contains(id.subject));
        away.native.Add(id, 0, BodyPhase::Standing);
    }
    void Kill()
    {
        home.actors.Kill(kForm);
        home.native.Add(id, 0, BodyPhase::Dead).awake = true;
        Speed(kStep);
    }
    void Speed(float aStep)
    {
        for (auto& part : home.native.At(id).sample.parts)
            part.linear.x = aStep / 0.033f;
    }
    void Fly() // One frame of the fall.
    {
        Frame();
        home.native.Move(id, x += kStep);
    }
    void Land()
    {
        Speed(0);
        Frame(50);
    }
};
} // namespace

TEST_CASE_METHOD(KilledInFlight, "A killed NPC's fall is claimed on its first frame, whenever its record is next read",
                 "[physics][ragdoll-start][req:features/physics:R1][req:features/physics:E10]")
{
    Frame(GENERATE(0, 1, 2, 3)); // Records are read every 100 ms, four of these frames.
    const auto killed = now;
    Kill();
    for (int i = 0; i < 8 && !away.game.Physics().Current(id); ++i)
        Fly();
    const auto first = away.Track(id).latest;
    CHECK(first.tick == killed);
    CHECK(first.parts.front().position.x == 0);
    for (int i = 0; i < 8; ++i)
        Fly();
    CHECK(away.native.Count(BodyWrite::Place) == 0);
    CHECK(away.native.stray == 0);
    Land();
    CHECK(away.native.At(id).sample.parts.front().position.x == Approx(x).margin(0.5));
}

TEST_CASE_METHOD(KilledInFlight, "A body thrown over an outdoor cell border lies where its owner's does",
                 "[physics][corpse-rest][req:features/physics:R1][req:general/same-on-every-game:R1]")
{
    constexpr float border = 4096;
    x = border - 4 * kStep;
    home.native.outdoors = away.native.outdoors = 0x3c;
    away.native.Add(id, x, BodyPhase::Standing);
    home.actors.Kill(kForm);
    home.native.Add(id, x, BodyPhase::Dead).awake = true;
    Speed(kStep);
    float shown = x, furthest{};
    for (int i = 0; i < 16; ++i)
    {
        Fly();
        const auto& copy = away.native.At(id).sample;
        if (copy.phase != BodyPhase::Dead)
            continue;
        furthest = std::max(furthest, copy.parts.front().position.x - shown);
        shown = copy.parts.front().position.x;
    }
    REQUIRE(x > border + 10 * kStep);
    CHECK(shown > border);
    CHECK(furthest < 2 * kStep); // It flies over the border and is not placed beyond it.
    Speed(0);
    Frame(80);
    for (auto* game : {&home, &away})
    {
        const auto track = game->Track(id);
        CHECK(track.resting);
        CHECK(track.latest.root.cell == GeneratedCell(0x3c, 1, 0));
        CHECK(game->native.At(id).sample.parts.front().position.x == Approx(x).margin(0.5));
    }
    CHECK_FALSE(away.native.At(id).awake);
}

TEST_CASE_METHOD(KilledInFlight, "The report of a kill already has what the corpse dropped and gained",
                 "[copies][ragdoll-start][req:general/same-on-every-game:R1]")
{
    Frame(GENERATE(0, 1, 2, 3));
    const ItemId sword{1234}, deathItem{4321};
    // 37896 drops the weapon (37320) and adds the death items before it returns.
    auto& actor = *home.actors.population->front().actor;
    REQUIRE(actor.hands.right == sword);
    Kill();
    actor.hands.right = {};
    actor.inventory = {{ItemId{788}, 1, true}, {deathItem, 1, false}};
    const auto record = [&] -> const ActorReport& {
        return away.game.Actors().Status()->actors.at(id.subject).record.actor;
    };
    for (int i = 0; i < 8 && !record().state.dead; ++i)
        Fly();
    REQUIRE(record().state.dead);
    CHECK(record().hands.right == ItemId{});
    CHECK(record().inventory == actor.inventory);
}

TEST_CASE_METHOD(KilledInFlight, "A ragdoll that starts late takes up the flight over 0.2 s, with no limb snapped round",
                 "[physics][ragdoll-start][req:features/physics:R1][req:features/physics:E10]")
{
    constexpr float turn = 1.5f; // radians between the two games' arms at the death
    const int late = GENERATE(2, 3); // frames: a slow game starts further behind the flight
    away.native.ragdollDelay = late;
    const float gap = late == 2 ? 64 : 64 + kStep;
    Kill();
    home.native.At(id).sample.parts.back().rotation = {std::sin(turn / 2), 0, 0, std::cos(turn / 2)};
    while (away.native.At(id).sample.phase != BodyPhase::Dead || away.native.Count(BodyWrite::Steer) == 0)
        Fly();
    const auto angle = [](const RigidPose& aPart) { return 2 * std::atan2(aPart.rotation.x, aPart.rotation.w); };
    auto last = away.native.At(id).sample.parts;
    CHECK(angle(last.back()) <= turn * 0.033f / 0.2f + 0.01f);
    CAPTURE(last.front().position.x, away.native.writes.back().parts.front().linear.x, x);
    float fastest{}, quickest{};
    for (int i = 0; i < 6; ++i)
    {
        Fly();
        const auto parts = away.native.At(id).sample.parts;
        fastest = std::max(fastest, parts.front().position.x - last.front().position.x);
        quickest = std::max(quickest, angle(parts.back()) - angle(last.back()));
        last = parts;
    }
    CHECK(away.native.Count(BodyWrite::Place) == 0);
    CHECK(away.native.stray == 0);
    CHECK(fastest <= kStep + gap * 0.033f / 0.2f); // the owner's own speed and the gap's
    CHECK(quickest <= turn * 0.033f / 0.2f + 0.01f);
    Land();
    CHECK(angle(away.native.At(id).sample.parts.back()) == Approx(turn).margin(0.01));
    CHECK(away.native.At(id).sample.parts.front().position.x == Approx(x).margin(0.5));
}

TEST_CASE_METHOD(KilledInFlight, "A ragdoll far behind the flight is placed into it and not thrown past it",
                 "[physics][ragdoll-start][req:features/physics:R1][req:features/physics:E10]")
{
    away.native.ragdollDelay = 6; // 264 units at most behind the flight
    Kill();
    for (int i = 0; i < 20; ++i)
    {
        Fly();
        for (const auto& part : away.native.At(id).sample.parts) // none before the ragdoll starts
            CHECK(part.position.x <= x);
    }
    CHECK(away.native.Count(BodyWrite::Place) == 1);
    Land();
    CHECK(away.native.At(id).sample.parts.front().position.x == Approx(x).margin(0.5));
    CHECK(away.native.At(id).sample.root.x == Approx(x).margin(0.5));
}
