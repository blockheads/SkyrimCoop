#include <catch2/catch.hpp>
#include <core/PlaybackClock.h>

using namespace Coop;

namespace
{
constexpr SubjectId actor{1};
constexpr PlayerId writer{1};
}

TEST_CASE("A graph report cannot turn playback delay into permanent network jitter",
          "[copy-clock][arrival-clock][req:general/close-enough:R4]")
{
    const bool gap = GENERATE(false, true);
    const bool graph = GENERATE(false, true);
    const uint64_t offset = GENERATE(0u, 100000u);
    PlaybackClock clock;
    uint64_t now = 100000;
    REQUIRE(clock.Observe(actor, writer, {now + offset}, now, false).value == now);
    const auto frame = [&](uint64_t dt, bool point) {
        now += dt;
        if (point)
            clock.Graph(actor, writer, {now + offset - 10});
        const auto mapped = clock.Observe(actor, writer, {now + offset - 25}, now, true);
        clock.Advance(now);
        return now - mapped.value;
    };
    for (int i = 0; i < 100; ++i)
        frame(33, false);
    REQUIRE(now - clock.Tick() == 85);
    if (gap)
    {
        const auto queued = clock.Observe(actor, writer, {now + offset + 10}, now + 2935, true);
        REQUIRE(queued.value == now + 10);
        frame(2935, false);
        CHECK(now - clock.Tick() == 85);
    }
    for (int i = 0; i < 3; ++i)
        frame(33, false);
    CHECK(frame(33, graph) == 25);
    for (int i = 0; i < 1800; ++i)
        frame(33, false);
    CHECK(frame(33, false) == 25);
    CHECK(now - clock.Tick() == 85);
}

TEST_CASE("Only a local stall discounts samples on the frame they are drained",
          "[copy-clock][arrival-clock][req:general/close-enough:R4]")
{
    PlaybackClock clock;
    clock.Advance(10000);
    REQUIRE(clock.Observe(actor, writer, {10000}, 10000, false).value == 10000);
    const uint64_t dt = GENERATE(33u, 1000u, 2935u);
    const auto now = 10000 + dt;
    const auto late = clock.Observe(actor, writer, {now - 800}, now, true);
    REQUIRE(late.value == now - 800);
    clock.Advance(now);
    const auto before = clock.Tick();
    CHECK(before >= 9940);
    if (dt > 1000)
    {
        CHECK(now - before == 60);
        auto quiet = clock;
        quiet.Advance(now + 33);
        CHECK(now + 33 - quiet.Tick() == 60);
        const auto next = clock.Observe(actor, writer, {now + 33 - 340}, now + 33, true);
        CHECK(next.value == now + 33 - 340);
        clock.Advance(now + 33);
        CHECK(clock.Tick() >= before);
        CHECK(clock.Tick() < before + 33);
    }
    else
    {
        clock.Advance(now + 1100);
        CHECK(now + 1100 - clock.Tick() == 400);
    }
}

TEST_CASE("A real line spike expires even when graph updates continue",
          "[copy-clock][arrival-clock][req:general/close-enough:R4]")
{
    PlaybackClock clock;
    uint64_t now = 10000;
    clock.Advance(now);
    REQUIRE(clock.Observe(actor, writer, {now - 340}, now, true).value == now - 340);
    for (int i = 0; i < 1800; ++i)
    {
        now += 33;
        clock.Advance(now);
        if (i == 80)
            REQUIRE(now - clock.Tick() == 400);
        clock.Graph(actor, writer, {now + 23});
        const auto sample = clock.Observe(actor, writer, {now + 8}, now + 33, true);
        if (i == 1799)
            CHECK(sample.value == now + 8);
    }
    CHECK(now - clock.Tick() == 85);
}

TEST_CASE("A graph-only snapshot can be presented before the first sample from a different epoch",
          "[copy-clock][arrival-clock][req:general/close-enough:R4]")
{
    PlaybackClock clock;
    clock.Advance(10000);
    clock.Graph(actor, writer, {80000});
    CHECK(clock.Frame(actor, writer).Due({80000}));
    CHECK(clock.Observe(actor, writer, {80025}, 10025, true).value == 10025);
}

TEST_CASE("A quiet actor's inherited position cannot postpone its first live idle",
          "[copy-clock][arrival-clock][idle-clock][req:general/close-enough:R4]")
{
    const uint64_t idle = GENERATE(20u, 300u, 2000u, 10000u, 60000u);
    const uint64_t offset = GENERATE(0u, 5000000u);
    PlaybackClock clock;
    uint64_t now = 1000000;
    clock.Advance(now);
    const WriterTick state{now + offset - idle};
    const auto position = clock.Observe(actor, writer, state, now, false);
    const WriterTick first{now + offset - 10};
    for (int i = 0; i < 2; ++i)
    {
        clock.Graph(actor, writer, {now + offset - 10});
        now += 33;
        clock.Advance(now);
    }
    CAPTURE(idle, offset);
    CHECK(clock.Frame(actor, writer).Due(first));
    CHECK(clock.Observe(actor, writer, state, now, false).value == position.value);
}

TEST_CASE("A late position state cannot reset a graph or a live movement stream",
          "[copy-clock][arrival-clock][idle-clock][req:general/close-enough:R4]")
{
    PlaybackClock clock;
    clock.Advance(20000);
    clock.Graph(actor, writer, {90000});
    CHECK(clock.Observe(actor, writer, {80000}, 20000, false).value == 20000);
    CHECK(clock.Frame(actor, writer).Due({90000}));
    CHECK(clock.Observe(actor, writer, {90033}, 20033, true).value == 20033);
    CHECK(clock.Observe(actor, writer, {90066}, 20100, false).value == 20066);
    clock.Graph(actor, writer, {90500});
    CHECK(clock.Observe(actor, writer, {90099}, 20133, true).value == 20099);
    const PlayerId other{2};
    CHECK(clock.Observe(actor, other, {40000}, 20133, false).value == 20133);
    clock.Graph(actor, other, {50000});
    CHECK(clock.Frame(actor, other).Due({50000}));
    CHECK(clock.Frame(actor, writer).origin.Local({90100}).value == 20100);
}

TEST_CASE("A loading stall cannot pin a stationary actor behind its writer's live clock",
          "[copy-clock][arrival-clock][stall-clock][req:general/close-enough:R4]")
{
    const uint64_t offset = GENERATE(0u, 5000000u);
    const bool priorLive = GENERATE(false, true);
    constexpr SubjectId hostPlayer{2};
    constexpr SubjectId delayedGuard{3};
    PlaybackClock clock;
    uint64_t now = 1000000;
    clock.Advance(now);
    if (priorLive)
    {
        REQUIRE(clock.Observe(hostPlayer, writer, {now + offset - 25}, now, true).value == now - (offset ? 0 : 25));
        now += 33;
        clock.Advance(now);
    }

    // Guest spends 2203 ms in a loading screen while the host enters a populated city.
    const uint64_t stalledAt = now;
    now += 2203;
    const WriterTick staleState{stalledAt + offset - 75};
    const WriterTick staleSample{stalledAt + offset - 45};
    static_cast<void>(clock.Observe(actor, writer, staleState, now, false));
    static_cast<void>(clock.Observe(actor, writer, staleSample, now, true));
    static_cast<void>(clock.Observe(delayedGuard, writer, staleSample, now, true));
    clock.Advance(now);

    // Three frames later the reliable channel finishes draining a 455 ms old rest state for another guard.
    for (int i = 0; i < 3; ++i)
    {
        now += 50;
        clock.Advance(now);
    }
    static_cast<void>(clock.Observe(delayedGuard, writer, {now + offset - 455}, now, false));

    const WriterTick refreshed{now + offset - 30};
    clock.Graph(actor, writer, refreshed);
    clock.Graph(delayedGuard, writer, refreshed);
    for (int i = 0; i < 3; ++i)
    {
        now += 33;
        clock.Advance(now);
    }
    CAPTURE(offset, priorLive);
    CHECK(clock.Frame(actor, writer).Due(refreshed));
    CHECK(clock.Frame(delayedGuard, writer).Due(refreshed));
}

TEST_CASE("A late first live sample tightens to the smallest latency seen on both one and two machines",
          "[copy-clock][arrival-clock][shared-clock][req:general/close-enough:R4]")
{
    const uint64_t offset = GENERATE(0u, 5000000u);
    const uint64_t old = GENERATE(25u, 150u, 300u, 390u, 600u, 2200u);
    constexpr SubjectId npcA{1};
    constexpr SubjectId npcB{2};
    constexpr SubjectId player{3};
    PlaybackClock clock;
    uint64_t now = 1000000;
    clock.Advance(now);
    now += 2200;
    clock.Advance(now);
    for (int i = 0; i < 3; ++i)
        clock.Advance(now += 33);
    static_cast<void>(clock.Observe(npcA, writer, {now + offset - old}, now, true));
    for (int i = 0; i < 1800; ++i)
    {
        clock.Advance(now += 33);
        static_cast<void>(clock.Observe(npcA, writer, {now + offset - 25}, now, true));
        static_cast<void>(clock.Observe(player, writer, {now + offset - 25}, now, true));
        static_cast<void>(clock.Observe(npcB, writer, {now + offset - 25}, now, false));
    }
    const auto lag = [&](SubjectId aSubject) {
        const auto frame = clock.Frame(aSubject, writer, {});
        uint64_t t = now + offset;
        while (!frame.Due({t}))
            --t;
        return now + offset - t;
    };
    CAPTURE(offset, old);
    CHECK(lag(player) == 85);
    CHECK(lag(npcA) == 85);
    CHECK(lag(npcB) == 85);

    // A genuine late sample after a good origin still raises jitter delay.
    clock.Advance(now += 33);
    const auto late = clock.Observe(player, writer, {now + offset - 225}, now, true);
    CHECK(now - late.value == (offset ? 200u : 225u));
    for (int i = 0; i < 40; ++i)
        clock.Advance(now += 33);
    CHECK(now - clock.Tick() >= 250);
}

TEST_CASE("A writer clock tracks slow forward drift and clock restarts without losing jitter",
          "[copy-clock][arrival-clock][shared-clock][req:general/close-enough:R4]")
{
    PlaybackClock clock;
    uint64_t now = 1000000;
    uint64_t writerNow = 6000000;
    clock.Advance(now);
    REQUIRE(clock.Observe(actor, writer, {writerNow - 25}, now, true).value == now);
    // Slow forward drift: writer advances 34 ms per 33 ms local frame.
    for (int i = 0; i < 200; ++i)
    {
        now += 33;
        writerNow += 34;
        clock.Advance(now);
        const auto mapped = clock.Observe(actor, writer, {writerNow - 25}, now, true);
        CHECK(mapped.value == now);
    }
    CHECK(now - clock.Tick() == 60);
    // Writer clock jumps ahead by 100 s (restart / forward epoch jump).
    now += 33;
    writerNow += 100033;
    clock.Advance(now);
    CHECK(clock.Observe(actor, writer, {writerNow - 25}, now, true).value == now);
    CHECK(clock.Frame(actor, writer).Due({writerNow - 90}));
}
