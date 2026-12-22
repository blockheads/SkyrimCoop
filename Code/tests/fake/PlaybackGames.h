#pragma once
#include <algorithm>
#include <fake/ActorGames.h>
#include <fake/FakeCells.h>
#include <fake/FakePlayback.h>
#include <fake/FixtureGame.h>

namespace Coop::Tests
{
constexpr SubjectId hall{345};
constexpr ActorKey source{world, guard, 123, 1, 2, 3};
constexpr ActorLife citizen{SubjectId{99}, LifeId{1}};
constexpr ActorKey citizenSource{world, citizen, 299, 1, 2, 3};

inline GraphPoint Loop(uint64_t aGeneration = 1, uint64_t aTick = 900)
{
    return {{{guard, aGeneration}, 10, 5}, aTick, 73, "ForgeLoop@0.4", {{3, 7}, 111, 9}, {}, {{54, true}}, true};
}
inline GraphInput Event(uint16_t aEvent)
{
    return {GraphOperation::Event, 0, 0, aEvent, {{43}, 5, 1}};
}
inline GraphInput StepAt(uint64_t aTick)
{
    return {GraphOperation::Update, aTick, 0.025f, 0, {{77}, 5, 2}};
}

struct PlaybackGames
{
    FakeInventory homeBag, awayBag;
    FakeCopies homeActors, awayActors;
    FakePlayback home{homeActors}, away{awayActors};
    FakeCells homeCells, awayCells;
    FixtureGame host;
    Game guest;
    uint64_t now{1000};
    explicit PlaybackGames(DialoguePort* apHome = nullptr, DialoguePort* apAway = nullptr,
                  WorldPort* apWorld = nullptr, WorldPort* apReplica = nullptr)
        : host(
              world, ana, ana, first,
              {.inventory = homeBag, .copies = &homeActors, .cells = &homeCells, .movement = &home, .animation = &home, .dialogue = apHome, .objects = apWorld}),
          guest(
              world, ben, ana, second,
              {.inventory = awayBag, .copies = &awayActors, .cells = &awayCells, .movement = &away, .animation = &away, .dialogue = apAway, .objects = apReplica})
    {
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}));
        home.local[guard.actor] = source;
        home.local[first.actor] = {world, first, 20, 2, 2, 2};
        away.local[second.actor] = {world, second, 20, 3, 2, 2};
        host.Actors().Report(Dressed(guard));
        Frames(9);
    }
    void Frame()
    {
        for (auto& packet : guest.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        host.UpdateAt(now);
        for (auto& packet : host.Outgoing())
        {
            REQUIRE(packet.destination == ben);
            guest.Bind(ana).Receive(std::move(packet.bytes));
        }
        guest.UpdateAt(now);
        awayActors.UpdateActors();
        host.BetweenFrames();
        guest.BetweenFrames();
        home.UpdateProcessLevels();
        away.UpdateProcessLevels();
    }
    void Frames(int aFrames)
    {
        for (int i = 0; i < aFrames; ++i)
            Frame();
    }
    // Time passes in frames, which is how a copy's one second counts it.
    void PlayFor(uint64_t aMs)
    {
        while (aMs)
        {
            const auto step = std::min<uint64_t>(aMs, 16);
            now += step;
            aMs -= step;
            Frame();
        }
    }
    ActorSample Start()
    {
        host.Movement().Change({MotionChange::Start, {guard, {}, 900, {hall}}});
        Frames(2);
        const auto* track = guest.Movement().Current(guard.actor);
        REQUIRE(track);
        return track->latest;
    }
    void Point(const GraphPoint& aPoint)
    {
        home.captured = aPoint;
        home.Emit(source, aPoint);
        Frames(2);
    }
};
} // namespace Coop::Tests
