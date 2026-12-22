#pragma once
#include <fake/ConversationGames.h>
#include <fake/FakeCombat.h>
#include <fake/FakeFollowers.h>
#include <fake/FakeCells.h>
#include <fake/FakeMap.h>
#include <fake/FakeSave.h>
#include <fake/FakeScenes.h>
#include <fake/FakeScripts.h>
#include <fake/FakeTime.h>
#include <fake/FakeTravel.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>
#include <movement/rules/Overlap.h>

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
    FakeConversation menu;
    FakeTravel native{playback};
    FakeSave files{items, copies};
    FakeTime clock;
    FakeCombat combat;
    FakeMap map;
    FakeCells cells;
    FakeScripts scripts;
    FakeScenes scenes;
    FakeWorld objects;
    FixtureGame game;
    bool followedDuringUpdate{};
    PlayerOverlaps overlaps;
    void Refresh(uint64_t aArrival = 0)
    {
        PlayerCapsules capsules;
        if (playback.player)
            capsules.emplace(0, PlayerCapsule{*playback.player, 20, 1});
        for (const auto& [id, copy] : copies.actors)
        {
            const auto at = playback.positions.find(id);
            const auto follower = followers.tracked.find(id);
            const bool follows = follower != followers.tracked.end() && follower->second == copy.key.body;
            if (at == playback.positions.end() || (!follows && copies.created.at(id) != CopyKind::Player))
                continue;
            const auto group = static_cast<uint16_t>(copy.key.registration + 1);
            capsules.emplace(copy.key.registration, PlayerCapsule{at->second, 20, group, follows});
        }
        overlaps = DecideOverlaps(overlaps, capsules, aArrival);
    }
    TravelingGame(PlayerId aPlayer, ActorLife aBody, Destination aStart, bool aTransfer = false)
        : game(world, aPlayer, ana, aBody,
               {.inventory = items,
                .copies = &copies,
                .cells = &cells,
                .movement = &playback,
                .saves = aTransfer ? &files : nullptr,
                .time = &clock,
                .combat = &combat,
                .travel = &native,
                .companions = &native,
                .dialogue = &menu,
                .objects = &objects,
                .scripts = &scripts, .followers = &followers,
                .maps = &map, .scenes = &scenes})
    {
        cells.others = 0;
        native.Stand(aStart);
        native.onLoaded = [this](const Destination&) { objects.Loaded3D(); };
        playback.onLanding = [this](const ActorKey& aKey) { Refresh(aKey.registration); };
        native.grid = {road.space, {{-2, 0}, {-1, 0}, {0, 0}, {1, 0}, {2, 0}}};
    }
    void Frame(uint64_t aNow)
    {
        native.Process(*game.Trips().Gate());
        const auto followed = native.follows.size();
        const auto arrivals = native.arrivals.size();
        game.UpdateAt(aNow);
        followedDuringUpdate |= native.follows.size() != followed;
        game.BetweenFrames();
        Refresh(arrivals != native.arrivals.size() ? kLocalArrival : 0);
        copies.Render();
    }
};

struct TravelGames
{
    TravelingGame home{ana, first, inn}, away{ben, second, inn}, other{cy, thirdTraveler, inn};
    FixtureGame& host = home.game;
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
    void DressPlayers()
    {
        host.Actors().Report(Dressed(first));
        guest.Actors().Report(Dressed(second));
        other.game.Actors().Report(Dressed(thirdTraveler));
        Frames(20);
    }
    void CopiesAt(Destination aPlace)
    {
        for (const auto* game : {&home, &away, &other})
        {
            size_t count{};
            for (const auto& [id, copy] : game->copies.actors)
                if (game->copies.created.at(id) == CopyKind::Player)
                {
                    CHECK(game->playback.positions.at(id) == aPlace.place);
                    ++count;
                }
            CHECK(count == 2);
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
