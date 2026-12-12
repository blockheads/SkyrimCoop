#pragma once
#include <fake/FakeFollowers.h>
#include <fake/FakeMap.h>
#include <fake/FakeSave.h>
#include <fake/FakeScenes.h>
#include <fake/FakeScripts.h>
#include <fake/FakeTime.h>
#include <fake/FakeTravel.h>
#include <fake/Party.h>

namespace Coop::Tests
{
constexpr Destination inn{0, {SubjectId{0x101}, 10, 2, 1, 0.6f}};
constexpr Destination jail{0, {SubjectId{0x102}, 20, 180, 400, 1.2f}};
constexpr Destination cave{0, {SubjectId{0x103}, 110, -20, 94, 1.8f}};
constexpr Destination road{5, {SubjectId{0x104}, 4, 4, 11, 2.4f}};
constexpr ActorLife thirdTraveler{SubjectId{0x300000002}, LifeId{1}};

struct TravelingGame
{
    FakeInventory items;
    FakeCopies copies;
    FakePlayback playback{copies};
    FakeFollowers followers;
    FakeTravel native{playback};
    FakeSave files{items, copies};
    FakeTime clock;
    FakeMap map;
    FakeScripts scripts;
    FakeScenes scenes;
    Game game;
    bool followedDuringUpdate{};
    TravelingGame(PlayerId aPlayer, ActorLife aBody, Destination aStart, bool aTransfer = false)
        : game(world, aPlayer, ana, aBody,
               {.inventory = items,
                .copies = &copies,
                .movement = &playback,
                .saves = aTransfer ? &files : nullptr,
                .time = &clock,
                .travel = &native,
                .companions = &native,
                .scripts = &scripts, .followers = &followers,
                .maps = &map, .scenes = &scenes})
    {
        native.Stand(aStart);
        native.grid = {road.space, {{-2, 0}, {-1, 0}, {0, 0}, {1, 0}, {2, 0}}};
    }
    void Frame(uint64_t aNow)
    {
        native.Process(*game.Trips().Gate());
        const auto followed = native.follows.size();
        game.UpdateAt(aNow);
        followedDuringUpdate |= native.follows.size() != followed;
        game.BetweenFrames();
    }
};

struct TravelGames
{
    TravelingGame home{ana, first, inn}, away{ben, second, inn}, other{cy, thirdTraveler, inn};
    Game& host = home.game;
    Game& guest = away.game;
    uint64_t now{100};
    TravelGames()
    {
        const Bag purse{{goldStack, 30}};
        REQUIRE(host.Join(ana, {first}, purse));
        REQUIRE(host.Join(ben, {second}, purse));
        REQUIRE(host.Join(cy, {thirdTraveler}, purse));
        Frames(12);
    }
    void Frames(unsigned aCount = 1)
    {
        for (unsigned i = 0; i < aCount; ++i)
        {
            for (auto& packet : guest.Outgoing())
                host.Bind(ben).Receive(std::move(packet.bytes));
            for (auto& packet : other.game.Outgoing())
                host.Bind(cy).Receive(std::move(packet.bytes));
            now += 16;
            home.Frame(now);
            for (auto& packet : host.Outgoing())
                (packet.destination == ben ? guest : other.game).Bind(ana).Receive(std::move(packet.bytes));
            away.Frame(now);
            other.Frame(now);
        }
    }
    void Together(Destination aPlace)
    {
        CHECK(home.native.Here() == aPlace);
        CHECK(away.native.Here() == aPlace);
        CHECK(other.native.Here() == aPlace);
    }
    void Outdoors()
    {
        home.native.queue = QueuedMove{road, 0, true};
        Frames(12);
        Together(road);
    }
};
} // namespace Coop::Tests
