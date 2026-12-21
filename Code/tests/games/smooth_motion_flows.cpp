#include <algorithm>
#include <cmath>
#include <cstddef>
#include <fake/PlaybackGames.h>
#include <vector>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(PlaybackGames, "A seated guard with a ten second old position plays the next idle on arrival",
                 "[copies][copy-clock][idle-clock][req:general/arriving-later:R6]")
{
    now = 10900;
    const auto position = Start();
    auto point = Loop(1, now - 10);
    point.state = "SitIdle";
    Point(point);
    home.Emit(source, {point.next, {StepAt(now)}});
    for (int frame = 0; frame < 6; ++frame)
    {
        now += 33;
        Frame();
    }
    CHECK(away.restores == std::vector{point});
    CHECK(away.steps.size() == 1);
    CHECK(away.positions.at(guard.actor) == position.place);
    CHECK(awayActors.visible.contains(guard.actor));
}

TEST_CASE_METHOD(PlaybackGames, "A walk keeps its pace between independent frames over the real motion wire",
                 "[copies][copy-clock][wire][req:general/close-enough:R2][req:general/close-enough:R3]")
{
    const int frame = GENERATE(7, 17, 33);
    const auto period = GENERATE(7u, 16u, 33u);
    auto sample = Start();
    uint64_t sent = now;
    for (unsigned i = 0; i < 150; ++i)
    {
        now += static_cast<unsigned>(frame);
        while (sent <= now)
        {
            sample.tick = sent;
            sample.place.x = static_cast<float>(sent - 900) * .125f;
            host.Movement().Report({sample, {}});
            host.UpdateAt(sent);
            for (auto& packet : host.Outgoing())
                guest.Bind(ana).Receive(std::move(packet.bytes));
            sent += period;
        }
        guest.UpdateAt(now);
        guest.BetweenFrames();
        CHECK(away.positions.at(guard.actor).x == Approx(static_cast<float>(guest.Movement().Playback() - 900) * .125f));
    }
}

TEST_CASE_METHOD(PlaybackGames, "A steady strafe keeps its speed when either game's frame callbacks jitter",
                 "[copies][copy-clock][strafe][req:general/close-enough:R2]")
{
    // copy-poses-every-frame-guest 20261220-160933. The controller advances by the engine's smoothed
    // frame length. A late callback and the short one following it are not a sprint and a stop.
    const bool lateOwner = GENERATE(false, true);
    homeActors.player = Dressed(first);
    home.player = Location{hall};
    home.frameSeconds = away.frameSeconds = .017f;
    Frames(10);
    float last{};
    unsigned stutters{};
    for (int i = 0; i < 120; ++i)
    {
        now += 17;
        const auto late = i % 4 == 2 ? 10u : 0u;
        home.player->x += 353.f * home.frameSeconds;
        for (auto& packet : guest.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        host.UpdateAt(now + (lateOwner ? late : 0));
        for (auto& packet : host.Outgoing())
            guest.Bind(ana).Receive(std::move(packet.bytes));
        guest.UpdateAt(now + 12 + (lateOwner ? 0 : late));
        awayActors.UpdateActors();
        host.BetweenFrames();
        guest.BetweenFrames();
        if (i < 20)
            continue;
        REQUIRE(away.positions.contains(first.actor));
        const auto x = away.positions.at(first.actor).x;
        if (i > 20 && std::abs((x - last) / away.frameSeconds - 353.f) > .35f * 353.f)
            ++stutters;
        last = x;
    }
    CAPTURE(lateOwner);
    CHECK(stutters == 0);
    CHECK(last > 600.f);
}

TEST_CASE_METHOD(PlaybackGames, "A guard takes each short walking step and leaves the floor quiet at rest",
                 "[copies][copy-clock][slow-walk][req:general/close-enough:R2]")
{
    auto sample = Start();
    const auto& step = away.controllerSteps[guard.actor];
    unsigned missed{};
    for (int i = 1; i <= 80; ++i)
    {
        now += 20;
        sample.tick = now;
        sample.place.x = .25f * static_cast<float>(i);
        host.Movement().Report({sample, {}});
        Frame();
        if (i > 20 && step.x != Approx(.25f))
            ++missed;
    }
    CHECK(missed == 0);
    sample.tick = now + 20;
    host.Movement().Change({MotionChange::Rest, sample});
    PlayFor(300);
    auto& shown = away.positions.at(guard.actor);
    REQUIRE(shown == sample.place);
    // A supported controller can land just short. Repeated corrections wake nearby clutter.
    shown.x -= .04f;
    const auto landed = shown;
    for (int i = 0; i < 10; ++i)
    {
        now += 20;
        Frame();
        CHECK(away.targets.at(guard.actor) == sample.place);
        CHECK(step == LocalStep{});
        CHECK(shown == landed);
    }
}

TEST_CASE_METHOD(PlaybackGames, "A short first step out of a turn does not double the next stride",
                 "[copies][copy-clock][strafe][req:general/close-enough:R2]")
{
    const float made = GENERATE(0.f, .5f, 1.f);
    auto sample = Start();
    float previous{};
    unsigned after{};
    for (int i = 0; i < 32; ++i)
    {
        now += 20;
        sample.tick = now;
        // Two identical positions at the turn. Then the owner goes back eight units each frame.
        sample.place.x = 8.f * static_cast<float>(std::min(i, 21 - i));
        host.Movement().Report({sample, {}});
        Frame();
        auto& shown = away.positions.at(guard.actor);
        if (!after && previous == 80.f && shown.x < previous)
        {
            REQUIRE(shown.x == Approx(72.f));
            // Skyrim's post-simulation position after the first step from rest (202109 and 202626).
            shown.x = previous + made * (shown.x - previous);
            ++after;
        }
        else if (after)
        {
            CAPTURE(made, after, previous, shown.x);
            CHECK(previous - shown.x >= 8.f - .01f);
            CHECK(previous - shown.x <= 8.f * 1.35f);
            ++after;
        }
        previous = shown.x;
    }
    REQUIRE(after >= 8);
    CHECK(previous == Approx(8.f * (21 - 28)));
}

TEST_CASE_METHOD(PlaybackGames, "A copy turning through one sample keeps its stride on both legs",
                 "[copies][copy-clock][strafe][req:general/close-enough:R2]")
{
    // 211141 frames 297-485: the owner reverses through one position; samples can arrive a frame late.
    const int late = GENERATE(0, 1);
    auto sample = Start();
    std::vector<ActorSample> held;
    std::vector<float> shown;
    for (int i = 0; i < 40; ++i)
    {
        now += 20;
        sample.tick = now;
        sample.place.x = 8.f * static_cast<float>(10 - std::abs(i - 10));
        held.push_back(sample);
        if (!late || i != 10)
        {
            for (const auto& point : held)
                host.Movement().Report({point, {}});
            held.clear();
        }
        Frame();
        shown.push_back(away.positions.at(guard.actor).x);
    }
    // Out to 80 and back past 0 to -152: the copy travels both legs, not only within the bound.
    CHECK(*std::ranges::max_element(shown) > 70.f);
    CHECK(shown.back() < -100.f);
    // The owner stops as RecordMovement reports it: a repeated point, then a rest after 100 ms quiet.
    const auto stopped = now;
    for (int i = 0; i < 30; ++i)
    {
        now += 20;
        sample.tick = now;
        if (now - stopped == 20)
            host.Movement().Report({sample, {}, stopped});
        else if (now - stopped == 100)
            host.Movement().Change({MotionChange::Rest, sample});
        Frame();
        shown.push_back(away.positions.at(guard.actor).x);
    }
    for (size_t i = 1; i < shown.size(); ++i)
    {
        CAPTURE(late, i, shown[i - 1], shown[i]);
        CHECK(std::abs(shown[i] - shown[i - 1]) <= 8.f * 1.35f);
    }
    CHECK(shown.back() == sample.place.x);
    CHECK(guest.Movement().Current(guard.actor)->resting);
}

TEST_CASE_METHOD(PlaybackGames, "A late turn corrects a short guess over several frames and ends exactly at rest",
                 "[copies][copy-clock][net][req:general/close-enough:R2][req:general/close-enough:R3]")
{
    auto sample = Start();
    sample.tick = 1000;
    sample.place.x = 10;
    host.Movement().Report({sample, {}});
    Frame();
    now = 1150;
    Frame();
    const auto guessed = away.positions.at(guard.actor);
    REQUIRE(guessed.x > 15);
    sample.tick = 1100;
    sample.place.y = 10;
    host.Movement().Report({sample, {}});
    now += 10;
    Frame();
    auto last = away.positions.at(guard.actor);
    CHECK(std::hypot(last.x - guessed.x, last.y - guessed.y) < 3.f);
    sample.tick = 1200;
    host.Movement().Change({MotionChange::Rest, sample});
    for (int i = 0; i < 30; ++i)
    {
        now += 10;
        Frame();
        const auto at = away.positions.at(guard.actor);
        CHECK(std::hypot(at.x - last.x, at.y - last.y) < 3.f);
        last = at;
    }
    CHECK(last == sample.place);
    REQUIRE(guest.Movement().Current(guard.actor)->resting);
}

TEST_CASE_METHOD(PlaybackGames, "Late samples, loss and a quiet line change delay without changing the path",
                 "[copies][copy-clock][net][req:general/close-enough:R3][req:general/close-enough:R4]")
{
    auto sample = Start();
    uint64_t sent = now;
    float previous{};
    for (unsigned i = 0; i < 1500; ++i)
    {
        now += 7;
        const uint64_t transit = i < 500 ? 130 + (i % 5) * 7 : 0;
        while (sent + transit <= now)
        {
            sample.tick = sent;
            sample.place.x = static_cast<float>(sent - 900) * .12f;
            host.Movement().Report({sample, {}});
            host.UpdateAt(sent);
            for (auto& packet : host.Outgoing())
                if (packet.reliable || sent % 80 != 8)
                    guest.Bind(ana).Receive(std::move(packet.bytes));
            sent += 16;
        }
        guest.UpdateAt(now);
        guest.BetweenFrames();
        const float x = away.positions.at(guard.actor).x;
        if (i == 499)
        {
            const auto delay = now - guest.Movement().Playback();
            CHECK(delay >= 130 + 60);
            CHECK(delay <= 158 + 7 + 60);
        }
        CHECK(x >= previous - .001f);
        previous = x;
    }
    // A good line still has up to one receiving frame of scheduling delay.
    CHECK(now - guest.Movement().Playback() <= 67);
    CHECK(previous == Approx(static_cast<float>(guest.Movement().Playback() - 900) * .12f));
}

TEST_CASE_METHOD(PlaybackGames, "A first airborne interval is placed and the jump rises and lands once",
                 "[copies][copy-clock][copy-step][req:general/close-enough:R2]")
{
    auto sample = Start();
    const auto send = [&](uint64_t aTick, float aHeight) {
        sample.tick = aTick;
        sample.place.z = aHeight;
        sample.place.grounded = aHeight == 0;
        host.Movement().Report({sample, {}});
        Frame();
    };
    send(1000, 32);
    CHECK(away.moves.back() == TravelStep::Place);
    CHECK(away.positions.at(guard.actor).z == Approx(12.8f));
    send(1100, 58);
    float previous = away.positions.at(guard.actor).z;
    for (now = 1010; now <= 1570; now += 10)
    {
        if (now == 1100)
            send(1200, 74);
        else if (now == 1200)
            send(1300, 58);
        else if (now == 1300)
            send(1400, 32);
        else if (now == 1400)
            send(1500, 0);
        else
            Frame();
        const auto z = away.positions.at(guard.actor).z;
        if (now <= 1260)
            CHECK(z >= previous);
        else
            CHECK(z <= previous);
        CHECK(std::abs(z - previous) < 4.f);
        previous = z;
    }
    CHECK(previous == 0);
    CHECK(away.moves.back() == TravelStep::Drive);
}

TEST_CASE_METHOD(PlaybackGames, "A stalled game catches up over successive frames and a door cancels the correction",
                 "[copies][copy-clock][req:general/close-enough:R4][req:features/movement:R1]")
{
    auto sample = Start();
    sample.tick = 1000;
    sample.place.x = 10;
    host.Movement().Report({sample, {}});
    Frame();
    const auto before = away.positions.at(guard.actor);
    now += 1400;
    sample.tick = now;
    sample.place.x = 150;
    host.Movement().Report({sample, {}});
    Frame();
    CHECK(away.positions.at(guard.actor).x == Approx(before.x));
    float last = before.x;
    for (int i = 0; i < 8; ++i)
    {
        now += 16;
        Frame();
        const auto x = away.positions.at(guard.actor).x;
        CHECK(x > last);
        CHECK(x - last < 12);
        last = x;
    }
    if (GENERATE(false, true))
    {
        sample.tick = ++now;
        sample.place = {SubjectId{73}, -811, 500, 16};
        host.Movement().Change({MotionChange::Teleport, sample});
        Frame();
        CHECK(away.positions.at(guard.actor) == sample.place);
    }
    else
    {
        now += 180;
        Frame();
        CHECK(away.positions.at(guard.actor).x == Approx(160));
    }
}

TEST_CASE_METHOD(PlaybackGames, "A slow grant does not turn a continuous guest run into repeated teleports",
                 "[copies][copy-clock][net][req:general/close-enough:R3][req:features/movement:R1]")
{
    awayActors.player = Dressed(second);
    away.player = Location{hall};
    Frames(6);
    const auto step = [&] {
        now += 20;
        guest.UpdateAt(now);
        guest.BetweenFrames();
    };
    while (now < 1260)
        step();
    Frames(6);
    const auto* rest = guest.Movement().Current(second.actor);
    REQUIRE(rest);
    REQUIRE(rest->resting);
    away.player->x = 8;
    step();
    for (auto& packet : guest.Outgoing())
        host.Bind(ben).Receive(std::move(packet.bytes));
    host.UpdateAt(now);
    auto response = host.Outgoing();
    REQUIRE_FALSE(response.empty());
    for (int i = 0; i < 12; ++i)
    {
        away.player->x += 8;
        step();
    }
    for (auto& packet : response)
        guest.Bind(ana).Receive(std::move(packet.bytes));
    step();
    const auto action = guest.Movement().Current(second.actor)->latest.action;
    Frames(3);
    REQUIRE(host.Movement().Current(second.actor));
    CHECK(host.Movement().Current(second.actor)->latest.action == action);
    CHECK(host.Movement().Current(second.actor)->latest.place.x == away.player->x);
    away.player->x += 100;
    step();
    Frames(3);
    CHECK(host.Movement().Current(second.actor)->latest.action != action);
    CHECK(host.Movement().Current(second.actor)->latest.place.x == away.player->x);
}

TEST_CASE_METHOD(PlaybackGames, "A guest walking over an outdoor cell border never jumps on the host's screen",
                 "[copies][copy-step][cells][req:features/movement:R1][req:general/close-enough:R3]")
{
    const auto spot = [](float aX) { return Location{GeneratedCell(0x3c, aX < 4096.f ? 0 : 1, 0), aX, 100}; };
    awayActors.player = Dressed(second);
    away.player = spot(3900);
    Frames(6);
    auto shown = 3900.f;
    for (int i = 0; i < 60; ++i)
    {
        now += 20;
        away.player = spot(3900.f + 8.f * static_cast<float>(i));
        home.moves.clear();
        Frame();
        if (i > 15)
        {
            REQUIRE(home.positions.contains(second.actor));
            const auto& copy = home.positions.at(second.actor);
            INFO("frame " << i << ": " << shown << " -> " << copy.x);
            CHECK(copy.x >= shown);
            CHECK(copy.x - shown <= 12.f);
            CHECK(copy.cell == spot(copy.x).cell);
            CHECK(std::ranges::find(home.moves, TravelStep::Place) == home.moves.end());
            shown = copy.x;
        }
        else if (home.positions.contains(second.actor))
            shown = home.positions.at(second.actor).x;
    }
    CHECK(shown > 4250.f);
}

TEST_CASE_METHOD(PlaybackGames, "The host follows a guest over a border of cells it has not loaded",
                 "[copies][cells][req:features/movement:R1]")
{
    const auto spot = [](float aX) { return Location{GeneratedCell(0x3c, aX < 4096.f ? 0 : 1, 0), aX, 100}; };
    home.unloaded = {spot(0).cell, spot(5000).cell};
    awayActors.player = Dressed(second);
    away.player = spot(4000);
    Frames(6);
    for (int i = 0; i < 30; ++i)
    {
        now += 20;
        away.player = spot(4000.f + 8.f * static_cast<float>(i));
        Frame();
    }
    const auto* track = host.Movement().Current(second.actor);
    REQUIRE(track);
    CHECK(track->latest.place.cell == spot(5000).cell);
    CHECK(track->latest.place.x > 4200.f);
}

TEST_CASE_METHOD(PlaybackGames, "A guest across the grid keeps a nearby NPC at player cadence",
                 "[copies][copy-clock][npc-copies][req:general/close-enough:R5]")
{
    const SubjectId outpost{410};
    const SubjectId watcher{411};
    constexpr uint32_t form = 0x12aaa;
    homeActors.player = Dressed(first);
    awayActors.player = Dressed(second);
    home.player = Location{hall, 0, 0};
    away.player = Location{watcher, 0, 30};
    auto npc = Dressed({});
    npc.state.drawn = false;
    homeActors.population = std::vector<NpcObservation>{{form, 23, npc}};
    auto& walker = home.locations[23];
    walker = {outpost, 13000, 0};
    now += 160;
    Frames(14);
    const SubjectId id{form};
    REQUIRE(away.positions.contains(id));
    const auto registration = awayActors.actors.at(id).key;
    REQUIRE(awayActors.visible.at(id) == registration);
    walker.x += 4;
    now += 20;
    Frames(3);
    REQUIRE(guest.Movement().Current(id));
    CHECK(guest.Movement().Current(id)->latest.place.x == 13000);
    // Bring the guest, alone, into the neighbouring cell. The held sample is due immediately.
    away.player->x = 13000;
    Frames(6);
    CHECK(guest.Movement().Current(id)->latest.place.x == walker.x);
    for (int i = 0; i < 12; ++i)
    {
        walker.x += 4;
        now += 20;
        Frames(3);
        REQUIRE(guest.Movement().Current(id));
        CHECK(guest.Movement().Current(id)->latest.place.x == walker.x);
    }
    CHECK(away.positions.at(id).x > 13020);
    CHECK(awayActors.actors.at(id).key == registration);
}

TEST_CASE_METHOD(PlaybackGames, "A dressed model waits for its own landing while its neighbour stays visible",
                 "[copies][spawn-loading][req:general/arriving-later:R6][req:general/close-enough:R5]")
{
    REQUIRE(awayActors.actors.contains(guard.actor));
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    Start();
    REQUIRE(awayActors.visible.contains(guard.actor));
    CHECK(awayActors.visible.at(guard.actor) == awayActors.actors.at(guard.actor).key);

    awayActors.hasProcess = false;
    host.Actors().Report(Dressed(first));
    host.Movement().Change({MotionChange::Start, {first, {}, 920, {hall, 1}}});
    Frames(8);
    REQUIRE(awayActors.actors.contains(first.actor));
    CHECK_FALSE(awayActors.visible.contains(first.actor));
    CHECK(awayActors.visible.contains(guard.actor));
    auto& arriving = awayActors.actors.at(first.actor);
    const auto action = host.Movement().Current(first.actor)->latest.action;
    const Location spot{hall, 888, 42, 6, .8f};
    host.Movement().Change({MotionChange::Teleport, {first, action, 980, spot}});
    arriving.process = true;
    guest.Actors().Changed({arriving.key, arriving.key});
    Frames(10);
    REQUIRE(awayActors.visible.contains(first.actor));
    CHECK(away.positions.at(first.actor) == spot);
    CHECK(arriving.hands == Dressed(first).hands);
    CHECK(arriving.state == Dressed(first).state);
    CHECK(awayActors.visible.size() == 2);

    const auto old = arriving.key;
    awayActors.Rebuild(first.actor);
    away.positions[first.actor] = {hall, 885, 42, 6};
    awayActors.changes.push_back({old, arriving.key});
    Frame();
    CHECK_FALSE(awayActors.visible.contains(first.actor));
    CHECK(awayActors.visible.contains(guard.actor));
    Frames(10);
    CHECK(awayActors.visible.at(first.actor) == arriving.key);
    CHECK(away.positions.at(first.actor) == spot);
    CHECK(awayActors.visible.at(first.actor) != old);
}

TEST_CASE_METHOD(PlaybackGames, "An incoming graph and position must belong to the new model before it is seen",
                 "[copies][animation][copy-clock][req:general/arriving-later:R6][req:general/close-enough:R6]")
{
    away.deferGraph = true;
    const auto point = Loop();
    Point(point);
    Start();
    Frames(3);
    REQUIRE_FALSE(away.scheduled.expired());
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    const auto key = awayActors.actors.at(guard.actor).key;
    {
        const auto job = away.scheduled.lock();
        REQUIRE(job);
        static_cast<void>(job->Execute(key, away));
    }
    Frames(2);
    REQUIRE(awayActors.visible.contains(guard.actor));
    CHECK(awayActors.visible.at(guard.actor) == key);
    CHECK(away.graphs.at(guard.actor) == point);
    const auto old = awayActors.actors.at(guard.actor).key;
    awayActors.Rebuild(guard.actor);
    awayActors.changes.push_back({old, awayActors.actors.at(guard.actor).key});
    Frames(10);
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    host.Actors().RetireNpc(guard);
    Frames(5);
    CHECK_FALSE(awayActors.actors.contains(guard.actor));
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
}

TEST_CASE_METHOD(PlaybackGames, "Losing the motion packet at a gesture keeps the gesture on the interpolated stride",
                 "[copies][copy-clock][wire][animation][req:general/close-enough:R3][req:general/close-enough:R6]")
{
    auto sample = Start();
    const auto point = Loop();
    Point(point);
    sample.tick = 1000;
    sample.place.x = 100;
    host.Movement().Report({sample, {}});
    host.UpdateAt(now);
    REQUIRE_FALSE(host.Outgoing().empty()); // Lose this sample, keep the reliable graph.
    sample.tick = 1100;
    sample.place.x = 200;
    host.Movement().Report({sample, {}});
    home.Emit(source, {point.next, {Event(43), StepAt(1000)}});
    Frames(3);
    now = 1059;
    Frame();
    CHECK(away.events.empty());
    CHECK(away.positions.at(guard.actor).x == Approx(99));
    ++now;
    Frame();
    REQUIRE(away.events.size() == 1);
    CHECK(away.events.front().first == 43);
    CHECK(away.positions.at(guard.actor).x == Approx(100));
}

TEST_CASE_METHOD(PlaybackGames, "A final reliable stop received during a hitch catches up without a one-frame leap",
                 "[copies][copy-clock][req:general/close-enough:R3][req:general/close-enough:R4]")
{
    auto sample = Start();
    sample.tick = 1000;
    sample.place.x = 10;
    host.Movement().Report({sample, {}});
    Frame();
    const auto last = away.positions.at(guard.actor);
    sample.tick = 2000;
    sample.place.x = 110;
    host.Movement().Change({MotionChange::Rest, sample});
    now += 1400;
    Frame();
    REQUIRE(guest.Movement().Current(guard.actor)->resting);
    CHECK(away.positions.at(guard.actor) == last);
    float previous = last.x;
    for (int i = 0; i < 24; ++i)
    {
        now += 16;
        Frame();
        const auto x = away.positions.at(guard.actor).x;
        CHECK(x >= previous);
        CHECK(x <= previous + 7);
        previous = x;
    }
    CHECK(away.positions.at(guard.actor) == sample.place);
}

TEST_CASE_METHOD(PlaybackGames, "Ending an unavailable graph releases only the waiting model",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    away.deferGraph = true;
    Point(Loop());
    Start();
    REQUIRE_FALSE(away.scheduled.expired());
    REQUIRE_FALSE(awayActors.visible.contains(guard.actor));
    home.local.erase(guard.actor);
    Frames(4);
    CHECK(away.scheduled.expired());
    CHECK(awayActors.visible.at(guard.actor) == awayActors.actors.at(guard.actor).key);
    CHECK(away.restores.empty());
}

TEST_CASE_METHOD(PlaybackGames, "An already dead placed NPC in the loaded cell has no living movement grant",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    const ActorLife body{SubjectId{0x10123}, LifeId{1}};
    auto corpse = Dressed(body);
    corpse.state.dead = true;
    corpse.state.sneaking = false;
    corpse.state.drawn = false;
    corpse.hands = {};
    host.Actors().Report(corpse);
    Frames(10);
    REQUIRE(awayActors.created.at(body.actor) == CopyKind::Placed);
    CHECK_FALSE(guest.Movement().Current(body.actor));
    CHECK(awayActors.actors.at(body.actor).state.dead);
    CHECK(awayActors.visible.contains(body.actor));
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
}

TEST_CASE_METHOD(PlaybackGames, "Changing only the graph of a walking copy does not warp its controller",
                 "[copies][copy-step][req:general/close-enough:R2]")
{
    Start();
    auto& key = awayActors.actors.at(guard.actor).key;
    const auto old = key;
    ++key.graph;
    away.moves.clear();
    awayActors.changes.push_back({old, key});
    Frames(4);
    REQUIRE_FALSE(away.moves.empty());
    CHECK(std::ranges::find(away.moves, TravelStep::Place) == away.moves.end());
    CHECK(awayActors.visible.contains(guard.actor));
}

TEST_CASE_METHOD(PlaybackGames, "A model catches up work received during its first pose job before showing",
                 "[copies][spawn-loading][req:general/arriving-later:R6][req:general/close-enough:R6]")
{
    away.deferGraph = true;
    const auto point = Loop();
    Point(point);
    Start();
    const auto& key = awayActors.actors.at(guard.actor).key;
    const auto installing = away.scheduled.lock();
    REQUIRE(installing);
    home.Emit(source, {point.next, {StepAt(921), StepAt(933)}});
    Frames(2);
    REQUIRE(installing->Execute(key, away) == GraphResult::Applied);
    Frame();
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    const auto catchingUp = away.scheduled.lock();
    REQUIRE(catchingUp);
    REQUIRE(catchingUp != installing);
    REQUIRE(catchingUp->Execute(key, away) == GraphResult::Applied);
    Frame();
    CHECK(away.steps.size() == 2);
    CHECK(awayActors.visible.at(guard.actor) == key);
}

TEST_CASE_METHOD(PlaybackGames, "After missing the opening strides a held copy resumes without a single large step",
                 "[copies][copy-clock][net][req:general/close-enough:R3][req:general/close-enough:R4]")
{
    auto sample = Start();
    for (int i = 0; i < 20; ++i)
    {
        now += 16;
        Frame();
    }
    REQUIRE(away.positions.at(guard.actor).x == 0);
    sample.tick = now;
    sample.place.x = 84;
    host.Movement().Report({sample, {}});
    Frame();
    CHECK(away.positions.at(guard.actor).x == 0);
    float previous{};
    for (int i = 0; i < 23; ++i)
    {
        now += 16;
        Frame();
        const auto x = away.positions.at(guard.actor).x;
        CHECK(x >= previous);
        CHECK(x - previous < 10.f);
        previous = x;
    }
    CHECK(previous == Approx(104));
}

TEST_CASE_METHOD(PlaybackGames, "A long frame after a load does not use up the second a copy has to get ready",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R6]")
{
    away.deferGraph = true;
    Point(Loop());
    Start();
    REQUIRE_FALSE(awayActors.visible.contains(guard.actor));
    // Skyrim's own work after a load can fill one frame of over a second (dialogue-mouse-picks-fine, 060231).
    now += 1133;
    Frame();
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    const bool stuck = GENERATE(false, true);
    if (!stuck)
    {
        const auto job = away.scheduled.lock();
        REQUIRE(job);
        REQUIRE(job->Execute(awayActors.actors.at(guard.actor).key, away) == GraphResult::Applied);
        Frame();
        CHECK(awayActors.visible.contains(guard.actor));
        CHECK(guest.Actors().Waiting().timeouts == 0);
        return;
    }
    // A copy that never gets its pose is still shown after a second of play. A new model has its own second.
    PlayFor(800);
    const auto old = awayActors.actors.at(guard.actor).key;
    awayActors.Rebuild(guard.actor);
    awayActors.changes.push_back({old, awayActors.actors.at(guard.actor).key});
    PlayFor(900);
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    PlayFor(200);
    CHECK(awayActors.visible.contains(guard.actor));
    CHECK(guest.Actors().Waiting().timeouts == 1);
}

TEST_CASE_METHOD(PlaybackGames, "A copy of a sneaking NPC keeps its stance and shows on time",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    // FE00B880 kneels, which Skyrim counts as sneaking (dialogue-mouse-picks-fine).
    auto report = Dressed(guard);
    report.state.sneaking = true;
    host.Actors().Report(report);
    Frames(3);
    Start();
    REQUIRE(awayActors.visible.contains(guard.actor));
    CHECK(guest.Actors().Waiting().timeouts == 0);
    PlayFor(500);
    CHECK(awayActors.actors.at(guard.actor).state.sneaking);
    // It stands up when its owner does.
    report.state.sneaking = false;
    host.Actors().Report(report);
    Frames(5);
    CHECK_FALSE(awayActors.actors.at(guard.actor).state.sneaking);
}

TEST_CASE_METHOD(PlaybackGames, "A late position, outfit or pose cannot leave an attackable copy invisible",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    const auto stuck = GENERATE("position", "pose", "state", "build");
    const std::string_view reason = stuck;
    if (reason == "pose")
    {
        away.deferGraph = true;
        Point(Loop());
    }
    if (reason != "position")
        Start();
    if (reason == "state" || reason == "build")
    {
        awayActors.refuse = reason == "state" ? BuildStep::State : BuildStep::Hands;
        auto& actor = awayActors.actors.at(guard.actor);
        const auto old = actor.key;
        awayActors.Rebuild(guard.actor);
        awayActors.changes.push_back({old, actor.key});
        Frames(10);
    }
    const auto& copies = guest.Actors();
    REQUIRE(copies.Waiting().count == 1);
    PlayFor(999);
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    CHECK(copies.Waiting().oldestMs == 999);
    CHECK(copies.Waiting().timeouts == 0);
    PlayFor(1);
    CHECK(awayActors.visible.contains(guard.actor));
    CHECK(copies.Waiting().count == 0);
    CHECK(copies.Waiting().oldestMs == 0);
    CHECK(copies.Waiting().timeouts == 1);
    REQUIRE(awayActors.warnings.size() == 1);
    CHECK(awayActors.warnings.front() == reason);
    now += 1200;
    Frames(3);
    CHECK(awayActors.warnings.size() == 1);
}

TEST_CASE_METHOD(PlaybackGames, "A player still loading in another place stays hidden until its first report here",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    // The host's own game still loads: its reports come from a cell the guest has not loaded.
    constexpr SubjectId farm{346};
    const bool stuck = GENERATE(false, true);
    Start();
    REQUIRE(awayActors.visible.contains(guard.actor));
    away.unloaded.insert(farm);
    if (stuck)
        awayActors.refuse = BuildStep::Hands;
    host.Actors().Report(Dressed(first));
    host.Movement().Change({MotionChange::Start, {first, {}, 920, {farm, 1}}});
    Frames(8);
    REQUIRE(awayActors.actors.contains(first.actor));
    const auto& copies = guest.Actors();
    now += 5000;
    Frames(3);
    CHECK_FALSE(awayActors.visible.contains(first.actor));
    CHECK(copies.Waiting().count == 1);
    CHECK(copies.Waiting().timeouts == 0);
    CHECK(copies.Waiting().ownerAway == 1);
    CHECK(copies.Waiting().ownerAwayLongestMs == 5000);

    // Its own game shows it here: the copy appears where its owner stands.
    const auto action = host.Movement().Current(first.actor)->latest.action;
    const Location spot{hall, 888, 42, 6, .8f};
    host.Movement().Change({MotionChange::Teleport, {first, action, 980, spot}});
    Frames(10);
    if (!stuck)
    {
        REQUIRE(awayActors.visible.contains(first.actor));
        CHECK(away.positions.at(first.actor) == spot);
        CHECK(copies.Waiting().timeouts == 0);
        CHECK(awayActors.ownerWaits == std::vector<uint64_t>{5000});
        return;
    }
    // Any other wait counts from that first report here.
    PlayFor(999);
    CHECK_FALSE(awayActors.visible.contains(first.actor));
    PlayFor(1);
    CHECK(awayActors.visible.contains(first.actor));
    CHECK(copies.Waiting().timeouts == 1);
    REQUIRE(awayActors.warnings.size() == 1);
    CHECK(awayActors.warnings.front() == "build");
    CHECK(awayActors.ownerWaits == std::vector<uint64_t>{5000});
}

namespace
{
// Where the copy is in each frame it is drawn, after the engine's own update.
std::vector<Location> Film(PlaybackGames& aGames, SubjectId aCopy, int aFrames)
{
    std::vector<Location> film;
    for (int i = 0; i < aFrames; ++i)
    {
        aGames.Frame();
        if (aGames.awayActors.visible.contains(aCopy))
            film.push_back(aGames.away.positions.at(aCopy));
    }
    return film;
}

// No drawn frame moves farther than a step: the harness's race limit (BodyControl.h StandingTravel).
void CheckNoHop(const std::vector<Location>& aFilm)
{
    for (std::size_t i = 1; i < aFilm.size(); ++i)
    {
        INFO("drawn frame " << i);
        CHECK(std::hypot(aFilm[i].x - aFilm[i - 1].x, aFilm[i].y - aFilm[i - 1].y) <= 32.f);
    }
}
} // namespace

TEST_CASE_METHOD(PlaybackGames, "A player arriving on this player's spot is first drawn where its owner stands",
                 "[copies][spawn-loading][cells][req:general/arriving-later:R6][req:features/movement:R1]")
{
    // npc-copies-exterior: the host arrives from a place the guest has not loaded, on the spot where the guest stands.
    // Entering high process, 37618 fits the copy clear of the guest's player, 84 units off: in the frame of the move,
    // or frames later when its attach is queued.
    constexpr SubjectId farm{346};
    away.highDelay = GENERATE(0, 3);
    Start();
    away.unloaded.insert(farm);
    host.Actors().Report(Dressed(first));
    host.Movement().Change({MotionChange::Start, {first, {}, 920, {farm, 1}}});
    Frames(8);
    REQUIRE(awayActors.actors.contains(first.actor));
    REQUIRE_FALSE(awayActors.visible.contains(first.actor));
    const Location spot{hall, 888, 42, 6, .8f};
    away.player = spot;
    away.fitClear = 84;
    const auto action = host.Movement().Current(first.actor)->latest.action;
    host.Movement().Change({MotionChange::Teleport, {first, action, 980, spot}});
    const auto film = Film(*this, first.actor, 10);
    REQUIRE_FALSE(film.empty());
    CHECK(film.front() == spot);
    CHECK(film.back() == spot);
    CheckNoHop(film);
    CHECK(guest.Actors().Waiting().timeouts == 0);
}

TEST_CASE_METHOD(PlaybackGames, "A landed copy whose cell this game detaches is shown without waiting for a fit",
                 "[copies][spawn-loading][cells][req:general/arriving-later:R6][req:features/movement:R1]")
{
    // npc-copies 20261221-013011 inn round: five NPC copies outside got their models as the guest went inside. Only an
    // attached cell builds a controller (37171), so no fit can come: each was shown only by the one-second deadline.
    constexpr SubjectId yard{347};
    away.player = Location{hall, 888, 42, 6};
    away.fitClear = 84;
    away.highDelay = 200;
    host.Movement().Change({MotionChange::Start, {guard, {}, 900, {yard, 300, 20, 6}}});
    Point(Loop());
    Frames(2);
    REQUIRE(awayActors.actors.contains(guard.actor));
    REQUIRE(away.enteringHigh.contains(guard.actor));
    REQUIRE_FALSE(awayActors.visible.contains(guard.actor));
    away.unloaded.insert(yard);
    PlayFor(300);
    CHECK(awayActors.visible.contains(guard.actor));
    CHECK(guest.Actors().Waiting().timeouts == 0);
}

TEST_CASE_METHOD(PlaybackGames, "A drawn copy fitted off this player stays drawn and returns to its owner's spot",
                 "[copies][cells][req:features/movement:R1]")
{
    // Already on screen: the first-frame wait never hides it again. Its next placement fits nothing (37309).
    constexpr SubjectId yard{347};
    Start();
    host.Actors().Report(Dressed(first));
    host.Movement().Change({MotionChange::Start, {first, {}, 920, {hall, 1}}});
    Frames(8);
    REQUIRE(awayActors.visible.contains(first.actor));
    const Location spot{yard, 300, 20, 6, .8f};
    away.player = spot;
    away.fitClear = 84;
    const auto action = host.Movement().Current(first.actor)->latest.action;
    host.Movement().Change({MotionChange::Teleport, {first, action, 980, spot}});
    const auto film = Film(*this, first.actor, 10);
    CHECK(film.size() == 10);
    CHECK(film.back() == spot);
}

TEST_CASE_METHOD(PlaybackGames, "A late copy tells its age now and when it was last looked at",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    constexpr SubjectId farm{346};
    away.unloaded.insert(farm);
    host.Movement().Change({MotionChange::Start, {guard, {}, 900, {farm}}});
    Frames(2);
    REQUIRE(guest.Actors().Waiting().count == 1);
    PlayFor(400);
    // No frame runs while this game loads another place. That counts for 100 ms of its second.
    now += 1000;
    Frame();
    CHECK(awayActors.lateAges.empty());
    PlayFor(500);
    CHECK(awayActors.visible.contains(guard.actor));
    CHECK(awayActors.lateAges == std::vector<std::pair<uint64_t, uint64_t>>{{1896, 1900}});
}

TEST_CASE_METHOD(PlaybackGames, "An NPC reported from an unloaded place keeps the one-second deadline",
                 "[copies][spawn-loading][req:general/arriving-later:R6]")
{
    constexpr SubjectId farm{346};
    away.unloaded.insert(farm);
    host.Movement().Change({MotionChange::Start, {guard, {}, 900, {farm}}});
    Frames(2);
    const auto& copies = guest.Actors();
    REQUIRE(copies.Waiting().count == 1);
    PlayFor(999);
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    PlayFor(1);
    CHECK(awayActors.visible.contains(guard.actor));
    CHECK(copies.Waiting().timeouts == 1);
    CHECK(copies.Waiting().ownerAway == 0);
}

TEST_CASE_METHOD(PlaybackGames, "A town-sized hitch lands once instead of sprinting across the missing street",
                 "[copies][copy-clock][req:general/close-enough:R4][req:features/movement:R1]")
{
    auto sample = Start();
    now += 2000;
    sample.place.x = 1200;
    sample.tick = now;
    host.Movement().Report({sample, {}});
    Frame();
    CHECK(away.moves.back() == TravelStep::Place);
    CHECK(away.positions.at(guard.actor).x > 1100);
    CHECK_FALSE(away.targets.contains(guard.actor));
}

TEST_CASE_METHOD(PlaybackGames, "A distant fighting creature and a player keep full cadence beside a coarse walker",
                 "[copies][copy-clock][npc-copies][req:general/close-enough:R5]")
{
    homeActors.player = Dressed(first);
    home.player = Location{hall};
    auto npc = Dressed({});
    npc.state.drawn = false;
    NpcObservation fighter{0x122, 52, npc};
    fighter.fighting = true;
    homeActors.population = std::vector<NpcObservation>{{0x121, 51, npc}, fighter};
    home.locations[51] = {hall, 3600};
    home.locations[52] = {hall, 3800};
    now += 160;
    Frames(12);
    int walks{}, fights{}, playerSteps{};
    for (int i = 0; i < 12; ++i)
    {
        home.player->x += 2;
        home.locations[51].x += 2;
        home.locations[52].x += 2;
        now += 17;
        Frames(3);
        const auto sent = [&](SubjectId aId) {
            const auto* state = guest.Movement().Current(aId);
            REQUIRE(state);
            return state->latest.tick == now;
        };
        walks += sent(SubjectId{0x121});
        fights += sent(SubjectId{0x122});
        playerSteps += sent(first.actor);
    }
    CHECK(walks == 4);
    CHECK(fights == 12);
    CHECK(playerSteps == 12);
}

TEST_CASE_METHOD(PlaybackGames, "A stationary copy drained after a loading screen plays a fresh point on its writer's live clock",
                 "[copies][copy-clock][stall-clock][req:general/arriving-later:R6]")
{
    Point(Loop());
    Start();
    REQUIRE(awayActors.visible.contains(guard.actor));
    host.Movement().Change({MotionChange::Start, {first, {}, now, {hall}}});
    Frames(2);
    REQUIRE(host.Movement().Current(first.actor));
    now += 33;
    host.Movement().Report({{first, host.Movement().Current(first.actor)->latest.action, now, {hall, 4}}, {}});
    Frames(2);

    const ActorLife citizen{SubjectId{99}, LifeId{1}};
    const ActorKey citizenSource{world, citizen, 299, 1, 2, 3};
    home.local[citizen.actor] = citizenSource;
    const uint64_t arrivalStart = now;
    std::vector<std::string> queued;
    const auto pumpHost = [&](uint64_t aAt) {
        host.UpdateAt(aAt);
        for (auto& packet : host.Outgoing())
            queued.push_back(std::move(packet.bytes));
        host.BetweenFrames();
    };
    host.Actors().Report(Dressed(citizen));
    pumpHost(arrivalStart);
    pumpHost(arrivalStart + 10);
    host.Movement().Change({MotionChange::Start, {citizen, {}, arrivalStart + 20, {hall, 20}}});
    pumpHost(arrivalStart + 20);
    pumpHost(arrivalStart + 25);
    REQUIRE(host.Movement().Current(citizen.actor));
    const auto citizenAction = host.Movement().Current(citizen.actor)->latest.action;
    host.Movement().Report({{citizen, citizenAction, arrivalStart + 40, {hall, 20}}, {}});
    pumpHost(arrivalStart + 40);
    host.Movement().Change({MotionChange::Rest, {citizen, citizenAction, arrivalStart + 100, {hall, 20}}});
    pumpHost(arrivalStart + 100);

    // Guest stalls 2.2 s loading, drains the stale sample + rest, then gets a fresh point.
    now = arrivalStart + 2203;
    for (auto& bytes : queued)
        guest.Bind(ana).Receive(std::move(bytes));
    guest.UpdateAt(now);
    guest.BetweenFrames();

    auto fresh = Loop(1, now - 30);
    fresh.next.stream.body = citizen;
    fresh.state = "WhiterunIdle";
    home.captured = fresh;
    home.Emit(citizenSource, fresh);
    for (int i = 0; i < 6; ++i)
    {
        now += 33;
        Frame();
    }
    REQUIRE_FALSE(away.restores.empty());
    CHECK(away.restores.back().state == fresh.state);
    CHECK(awayActors.visible.contains(citizen.actor));
    CHECK(guest.Actors().Waiting().timeouts == 0);
}

TEST_CASE_METHOD(PlaybackGames, "A city arriving several seconds behind asks for the owner's current pose",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R6]")
{
    away.deferGraph = true;
    const auto point = Loop();
    Point(point);
    Start();
    const auto& key = awayActors.actors.at(guard.actor).key;
    const auto installing = away.scheduled.lock();
    REQUIRE(installing);
    GraphRun backlog{point.next};
    auto current = point;
    for (uint64_t i = 1; i <= 100; ++i)
    {
        current.tick = point.tick + i * 30;
        backlog.inputs.push_back(StepAt(current.tick));
        ++current.next.operation;
        ++current.next.update;
    }
    current.state = "MarketIdle";
    current.clips = {{3, "Pray"}};
    home.captured = current;
    home.Emit(source, backlog);
    now = 1100;
    Frame();
    REQUIRE(installing->Execute(key, away) == GraphResult::Applied);
    Frames(8);
    CHECK_FALSE(awayActors.visible.contains(guard.actor));
    // A duplicate of the pending refreshed point cannot wipe its in-flight clip read.
    REQUIRE(away.jobs.size() == 1);
    const auto clipJob = away.TakeJob();
    home.Emit(source, current);
    Frames(3);
    CHECK(away.jobs.empty());
    clipJob.Complete(7);
    Frames(3);
    const auto replacement = away.scheduled.lock();
    REQUIRE(replacement);
    REQUIRE(replacement->Execute(key, away) == GraphResult::Applied);
    Frame();
    CHECK(away.queued == std::vector<std::string>{"Pray"});
    CHECK(away.restores.back().state == current.state);
    CHECK(awayActors.visible.contains(guard.actor));
}

TEST_CASE_METHOD(PlaybackGames, "An arriving copy waiting for a fresh pose queues only files that pose can use",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R6]")
{
    // A turn has passed by the time the fresh pose comes. A guard leaning on a wall still leans.
    const bool passing = GENERATE(true, false);
    const bool answered = GENERATE(true, false);
    CAPTURE(passing, answered);
    const uint8_t slot = passing ? 3 : 4;
    auto old = Loop();
    old.clips = {{slot, passing ? "TurnLeft" : "Lean"}};
    GraphRun backlog{old.next};
    auto current = old;
    for (uint64_t i = 1; i <= 100; ++i)
    {
        current.tick = old.tick + i * 30;
        backlog.inputs.push_back(StepAt(current.tick));
        ++current.next.operation;
        ++current.next.update;
    }
    current.state = "MarketIdle";
    current.clips = {{slot, passing ? "TurnRight" : "Lean"}};
    if (answered)
        home.captured = current;
    home.Emit(source, old);
    home.Emit(source, backlog);
    Frames(2);
    Start();
    REQUIRE_FALSE(awayActors.visible.contains(guard.actor));
    // The lasting idle takes its place in the line before any answer.
    if (!answered)
        CHECK(away.queued == (passing ? std::vector<std::string>{} : std::vector<std::string>{"Lean"}));
    const auto play = [&](int aFrames) {
        for (int i = 0; i < aFrames; ++i)
        {
            now += 16;
            away.UpdateFiles();
            Frame();
        }
    };
    play(20);
    if (answered)
    {
        CHECK(away.queued == std::vector<std::string>{passing ? "TurnRight" : "Lean"});
        REQUIRE_FALSE(away.restores.empty());
        CHECK(away.restores.back().state == current.state);
        CHECK(awayActors.visible.contains(guard.actor));
        CHECK(guest.Actors().Waiting().timeouts == 0);
        return;
    }
    // With no answer the copy is still shown after its second, and then plays the pose it has.
    play(60);
    CHECK(awayActors.visible.contains(guard.actor));
    CHECK(away.queued == std::vector<std::string>{passing ? "TurnLeft" : "Lean"});
    REQUIRE_FALSE(away.restores.empty());
    CHECK(away.restores.back().state == old.state);
}

namespace
{
// The host player's reports arrive 340 ms old, which holds this guest's playback 400 ms back.
struct DistantHost : PlaybackGames
{
    const ActorLife citizen{SubjectId{99}, LifeId{1}};
    const ActorKey citizenSource{world, citizen, 299, 1, 2, 3};
    GraphPoint pose;
    bool streaming{};
    bool reading{true};
    uint64_t frames{}, reports{};
    DistantHost()
    {
        Start();
        host.Movement().Change({MotionChange::Start, {first, {}, now, {hall}}});
        Frames(2);
        for (int i = 0; i < 40; ++i)
            Play();
    }
    void Play()
    {
        now += 16;
        if (frames++ % 4 == 0)
        {
            const auto walk = host.Movement().Current(first.actor)->latest.action;
            host.Movement().Report({{first, walk, now - 340, {hall, static_cast<float>(++reports % 10)}}, {}});
        }
        if (streaming)
        {
            home.Emit(citizenSource, GraphRun{pose.next, {StepAt(now)}});
            ++pose.next.operation;
            ++pose.next.update;
        }
        if (reading)
            away.UpdateFiles();
        Frame();
        // One graph job a frame, as Skyrim's workers run them.
        if (const auto job = away.scheduled.lock(); away.deferGraph && job)
            (void)job->Execute(awayActors.actors.at(citizen.actor).key, away);
    }
    void Send(GraphPoint aPose)
    {
        pose = std::move(aPose);
        pose.next.stream.body = citizen;
        home.Emit(citizenSource, pose);
        streaming = true;
    }
    void Arrive(GraphPoint aPose)
    {
        home.local[citizen.actor] = citizenSource;
        host.Actors().Report(Dressed(citizen));
        host.Movement().Change({MotionChange::Start, {citizen, {}, now, {hall, 20}}});
        Send(std::move(aPose));
        for (int i = 0; i < 12 && !awayActors.actors.contains(citizen.actor); ++i)
            Play();
        REQUIRE(awayActors.actors.contains(citizen.actor));
        REQUIRE_FALSE(awayActors.visible.contains(citizen.actor));
    }
    [[nodiscard]] uint64_t Playback() const
    {
        const auto it = away.skeletons.find(citizen.actor);
        return it == away.skeletons.end() ? 0 : it->second.playback;
    }
};
} // namespace

TEST_CASE_METHOD(DistantHost, "An arriving copy reads its pose's files while the pose is not due yet",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R6]")
{
    auto praying = Loop(1, now);
    praying.clips = {{3, "Pray"}};
    Arrive(praying);
    for (int i = 0; i < 6; ++i)
        Play();
    REQUIRE(Playback() < praying.tick);
    CHECK(away.queued == std::vector<std::string>{"Pray"});
    CHECK(away.restores.empty());
    while (away.restores.empty() && now < praying.tick + 1000)
        Play();
    // The files are there, and the pose still waits for its own time.
    REQUIRE(away.restores.size() == 1);
    CHECK(Playback() >= praying.tick);
    CHECK(Playback() < praying.tick + 40);
    CHECK(away.queued.size() == 1);
    for (int i = 0; i < 60; ++i)
        Play();
    REQUIRE(awayActors.visible.contains(citizen.actor));

    // A visible copy still plays the old action, so its files stay until the new pose is due.
    auto sweeping = Loop(2, now);
    sweeping.clips = {{3, "Sweep"}};
    Send(sweeping);
    for (int i = 0; i < 6; ++i)
        Play();
    REQUIRE(Playback() < sweeping.tick);
    CHECK(away.queued.size() == 1);
    for (int i = 0; i < 60; ++i)
        Play();
    CHECK(away.queued.size() == 2);
    CHECK(away.restores.size() == 2);
}

TEST_CASE_METHOD(DistantHost, "An arriving copy level with playback is shown without waiting a second delay",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R6]")
{
    away.deferGraph = true;
    Arrive(Loop(1, now));
    while (away.restores.empty() && now < pose.tick + 1000)
        Play();
    REQUIRE(away.restores.size() == 1);
    for (int i = 0; i < 4; ++i)
        Play();
    CHECK(awayActors.visible.contains(citizen.actor));
    CHECK(guest.Actors().Waiting().timeouts == 0);
}

TEST_CASE_METHOD(DistantHost, "An arriving copy behind playback stays hidden until it has caught up",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R6][req:general/close-enough:R4]")
{
    away.deferGraph = true;
    reading = false;
    auto praying = Loop(1, now);
    praying.clips = {{3, "Pray"}};
    Arrive(praying);
    // Its files come 240 ms after the pose was due, so fifteen updates wait with it.
    while (Playback() < praying.tick + 240)
        Play();
    REQUIRE(away.restores.empty());
    reading = true;
    const auto behind = [&] {
        const auto played = guest.Graphs().Played();
        const auto it = std::ranges::find(played, citizen.actor,
                                          [](const GraphTime& aTime) { return aTime.actor.body.actor; });
        return it == played.end() ? UINT64_MAX : Playback() - std::min(Playback(), it->tick);
    };
    size_t hiddenJobs{};
    for (int i = 0; i < 60 && !awayActors.visible.contains(citizen.actor); ++i)
    {
        Play();
        hiddenJobs += !away.restores.empty() && !awayActors.visible.contains(citizen.actor);
    }
    REQUIRE(awayActors.visible.contains(citizen.actor));
    CHECK(guest.Actors().Waiting().timeouts == 0);
    CHECK(hiddenJobs >= 3);
    // What is left fits in the next job, as for any visible copy.
    CHECK(behind() <= 64);
    Play();
    Play();
    CHECK(behind() <= 32);
}

TEST_CASE_METHOD(PlaybackGames, "A visible guard never jumps to a requested point on a new stream",
                 "[copies][spawn-loading][arrival-pose][req:general/arriving-later:R4]")
{
    Point(Loop());
    Start();
    REQUIRE(awayActors.visible.contains(guard.actor));
    away.deferGraph = true;
    auto point = Loop(2);
    Point(point);
    const auto installing = away.scheduled.lock();
    REQUIRE(installing);
    GraphRun backlog{point.next};
    for (uint64_t i = 1; i <= 100; ++i)
        backlog.inputs.push_back(StepAt(point.tick + i * 30));
    home.Emit(source, backlog);
    point.next.operation += 100;
    point.next.update += 100;
    point.tick += 3000;
    home.captured = point;
    Frames(10);
    CHECK(away.scheduled.lock() == installing);
}

TEST_CASE_METHOD(PlaybackGames, "Tightening a writer clock origin mid-walk never steps back or drops graph updates",
                 "[copies][copy-clock][shared-clock][req:general/close-enough:R2][req:general/close-enough:R4]")
{
    constexpr uint64_t kEpochOffset = 5000000;
    Point(Loop(1, now + kEpochOffset - 350));
    host.Movement().Change({MotionChange::Start, {guard, {}, now + kEpochOffset - 350, {hall, 0}}});
    Frames(2);
    REQUIRE(host.Movement().Current(guard.actor));
    const auto action = host.Movement().Current(guard.actor)->latest.action;
    // First live sample arrives 350 ms late on a different clock epoch.
    host.Movement().Report({{guard, action, now + kEpochOffset - 350, {hall, 10}}, {}});
    Frames(2);
    REQUIRE(awayActors.visible.contains(guard.actor));

    // Queue ordered graph updates while the origin tightens by 325 ms on the next live samples.
    GraphRun run{Loop(1, now + kEpochOffset - 350).next};
    std::vector<float> expectedSteps;
    for (uint64_t i = 1; i <= 6; ++i)
    {
        auto input = StepAt(now + kEpochOffset - 350 + i * 33);
        input.step = 0.01f * static_cast<float>(i);
        run.inputs.push_back(input);
        expectedSteps.push_back(input.step);
    }
    home.Emit(source, run);

    float lastX = away.positions.at(guard.actor).x;
    for (int i = 1; i <= 15; ++i)
    {
        now += 33;
        const float targetX = 10.f + static_cast<float>(i) * 4.f;
        host.Movement().Report({{guard, action, now + kEpochOffset - 25, {hall, targetX}}, {}});
        Frame();
        const float currentX = away.positions.at(guard.actor).x;
        CHECK(currentX >= lastX - 0.01f);
        lastX = currentX;
    }
    CHECK(lastX > 50.f);
    CHECK(away.steps == expectedSteps);
}
