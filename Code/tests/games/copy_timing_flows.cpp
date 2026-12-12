#include <algorithm>
#include <cmath>
#include <fake/PlaybackGames.h>
#include <set>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(PlaybackGames, "A missing stride predicts at most one interval and never projects a landing lower",
                 "[copies][copy-clock][req:general/close-enough:R3]")
{
    auto sample = Start();
    sample.tick = 1000;
    sample.place.x = 10;
    if (GENERATE(true, false))
    {
        sample.place.z = -30;
        sample.place.grounded = false;
    }
    host.Movement().Sample(world, sample);
    Frame();
    now = 1110;
    Frame();
    REQUIRE(guest.Movement().Playback() == 1050);
    CHECK(away.positions.at(guard.actor).x == Approx(15.f));
    CHECK(away.positions.at(guard.actor).z == sample.place.z);
    for (int i = 0; i < 4; ++i)
    {
        now += 100;
        Frame();
        CHECK(away.positions.at(guard.actor).x == Approx(20.f));
        CHECK(away.positions.at(guard.actor).z == sample.place.z);
    }
}

TEST_CASE_METHOD(PlaybackGames, "A guest running sixty milliseconds ahead keeps its own stamps and even strides",
                 "[copies][copy-clock][wire][req:general/close-enough:R2][req:general/close-enough:R4]")
{
    guest.Actors().Report(Dressed(second));
    guest.Movement().Change({MotionChange::Start, {second, {}, now + 60, {hall}}});
    Frames(12);
    REQUIRE(host.Movement().Current(second.actor));
    auto sample = guest.Movement().Current(second.actor)->latest;
    std::set<uint64_t> sent, received;
    int uneven{};
    float previous{};
    for (int i = 1; i <= 360; ++i)
    {
        now += 17;
        sample.tick = now + 60;
        sent.insert(sample.tick);
        sample.place.x = static_cast<float>(i) * 5.1f;
        guest.Movement().Sample(world, sample);
        guest.UpdateAt(sample.tick);
        // Occasionally the guest finishes after the host. Its next update then delivers two packets.
        if (i % 3 != 1)
            for (auto& packet : guest.Outgoing())
                host.Bind(ben).Receive(std::move(packet.bytes));
        host.UpdateAt(now);
        host.BetweenFrames();
        for (auto& packet : host.Outgoing())
            guest.Bind(ana).Receive(std::move(packet.bytes));
        const float x = home.positions.at(second.actor).x;
        if (i > 180)
        {
            received.insert(host.Movement().Current(second.actor)->latest.tick);
            uneven += std::abs(x - previous - 5.1f) > 1.7f;
        }
        previous = x;
    }
    CHECK(received.size() > 50);
    CHECK(std::ranges::includes(sent, received));
    CHECK(uneven <= 2);
    const auto playback = host.Movement().Playback();
    CHECK(now - playback <= 65);
    CHECK(previous == Approx(static_cast<float>(playback - 1060) * .3f));
}

TEST_CASE_METHOD(PlaybackGames, "Dropped guest strides never stall a run or snap a reversing strafe backwards",
                 "[copies][copy-clock][net][req:general/close-enough:R3]")
{
    guest.Actors().Report(Dressed(second));
    guest.Movement().Change({MotionChange::Start, {second, {}, now, {hall}}});
    Frames(12);
    auto sample = guest.Movement().Current(second.actor)->latest;
    const bool turns = GENERATE(false, true);
    uint64_t last{}, newest{}, gap{};
    int received{};
    float previous{};
    std::deque<std::pair<uint64_t, std::string>> wire;
    for (int i = 1; i <= 420; ++i)
    {
        now += 17;
        sample.tick = now;
        sample.place.x += turns && (i / 20) % 2 ? -5.1f : 5.1f;
        guest.Movement().Sample(world, sample);
        guest.UpdateAt(now);
        for (auto& packet : guest.Outgoing())
            if (packet.reliable || (i % 13 != 0 && i % 13 != 1))
                wire.emplace_back(now + (i % 3 == 1 ? 51 : 34), std::move(packet.bytes));
        while (!wire.empty() && wire.front().first <= now)
        {
            host.Bind(ben).Receive(std::move(wire.front().second));
            wire.pop_front();
        }
        host.UpdateAt(now);
        host.BetweenFrames();
        for (auto& packet : host.Outgoing())
            guest.Bind(ana).Receive(std::move(packet.bytes));
        const auto tick = host.Movement().Current(second.actor)->latest.tick;
        if (tick > newest && i > 30)
        {
            if (last)
                gap = std::max(gap, now - last);
            last = now;
            newest = tick;
            ++received;
        }
        const auto x = home.positions.at(second.actor).x;
        if (i > 120)
        {
            CHECK(std::abs(x - previous) <= 10.2f);
            if (!turns)
                CHECK(x >= previous);
        }
        previous = x;
    }
    CHECK(received > 50);
    CHECK(gap < 120);
    CHECK(now - newest < 120);
    CHECK(now - host.Movement().Playback() < 200);
}

TEST_CASE_METHOD(PlaybackGames, "Two player jumps land once each on the other game in either direction",
                 "[copies][copy-clock][copy-step][req:general/close-enough:R2]")
{
    const bool fromGuest = GENERATE(true, false);
    auto& owner = fromGuest ? guest : host;
    auto& observer = fromGuest ? host : guest;
    auto& display = fromGuest ? home : away;
    const auto body = fromGuest ? second : first;
    owner.Actors().Report(Dressed(body));
    owner.Movement().Change({MotionChange::Start, {body, {}, now, {hall}}});
    Frames(12);
    auto sample = owner.Movement().Current(body.actor)->latest;
    const auto height = [](uint64_t aMs) {
        const auto t = static_cast<float>(aMs) / 1000.f;
        return std::max(0.f, 329.f * t - 365.f * t * t);
    };
    for (int jump = 0; jump < 2; ++jump)
    {
        const auto start = now;
        float peak{};
        int landings{};
        bool up{};
        for (int i = 0; i < 140; ++i)
        {
            now += 10;
            sample.tick = now;
            sample.place.z = height(now - start);
            sample.place.grounded = sample.place.z == 0.f;
            owner.Movement().Sample(world, sample);
            Frames(3);
            const auto tick = observer.Movement().Playback();
            const auto z = display.positions.at(body.actor).z;
            CHECK(std::abs(z - height(tick > start ? tick - start : 0)) < 1.f);
            peak = std::max(peak, z);
            if (up && z == 0)
                ++landings;
            up = z > 0;
        }
        CHECK(peak > 70.f);
        CHECK(landings == 1);
        CHECK_FALSE(up);
    }
}

TEST_CASE_METHOD(PlaybackGames, "Each change of strafe direction and its gesture follow the turning player's footfall",
                 "[copies][copy-clock][animation][req:general/close-enough:R6]")
{
    host.Actors().Report(Dressed(first));
    host.Movement().Change({MotionChange::Start, {first, {}, 900, {hall}}});
    Frames(10);
    const auto key = home.local.at(first.actor);
    auto point = Loop(key.graph);
    point.next.stream.body = first;
    home.captured = point;
    home.Emit(key, point);
    Frames(4);
    auto sample = host.Movement().Current(first.actor)->latest;
    for (unsigned turn = 0; turn < 8; ++turn)
    {
        const auto stamp = 1000 + 200 * turn;
        auto step = StepAt(stamp);
        step.variables.words = {turn + 10};
        home.Emit(key, {point.next, {Event(87), step}});
        point.next.operation += 2;
        ++point.next.update;
        sample.tick = stamp;
        sample.place.x = turn % 2 ? 0.f : 40.f;
        host.Movement().Sample(world, sample);
        Frames(3);
        const auto extreme = sample.place.x;
        sample.tick += 100;
        sample.place.x += turn % 2 ? 20.f : -20.f;
        host.Movement().Sample(world, sample);
        Frames(3);
        while (now < stamp + 60)
        {
            CHECK(away.events.size() == turn);
            now += 10;
            Frame();
        }
        REQUIRE(guest.Movement().Playback() == stamp);
        REQUIRE(away.events.size() == turn + 1);
        CHECK(away.graphs.at(first.actor).variables == step.variables);
        CHECK(away.positions.at(first.actor).x == Approx(extreme));
        now += 10;
        Frame();
        const auto displacement = away.positions.at(first.actor).x - extreme;
        CHECK(displacement == Approx(turn % 2 ? 2.f : -2.f));
    }
}

TEST_CASE_METHOD(PlaybackGames, "A replacement model starts on the live path during an overshoot correction",
                 "[copies][copy-clock][req:general/arriving-later:R6]")
{
    auto sample = Start();
    sample.tick = 1000;
    sample.place.x = 10;
    host.Movement().Sample(world, sample);
    Frame();
    now = 1150;
    Frame();
    REQUIRE(away.positions.at(guard.actor).x > 15);
    sample.tick = 1100;
    sample.place.x = 0;
    host.Movement().Sample(world, sample);
    now += 10;
    Frame();
    REQUIRE(away.positions.at(guard.actor).x > 10);
    const auto old = awayActors.actors.at(guard.actor).key;
    awayActors.Rebuild(guard.actor);
    const auto fresh = awayActors.actors.at(guard.actor).key;
    guest.Actors().Changed({old, fresh});
    Frames(10);
    CHECK(awayActors.visible.at(guard.actor) == fresh);
    const auto tick = guest.Movement().Playback();
    CHECK(tick > 1000);
    CHECK(away.positions.at(guard.actor).x == Approx((1100.f - static_cast<float>(tick)) / 10.f));
}
