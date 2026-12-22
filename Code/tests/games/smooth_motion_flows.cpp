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
