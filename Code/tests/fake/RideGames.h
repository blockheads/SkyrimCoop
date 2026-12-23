#pragma once
#include <fake/FakeDeath.h>
#include <fake/FakeFollowers.h>
#include <fake/FakeMagic.h>
#include <fake/FakeMounts.h>
#include <fake/FakeSave.h>
#include <fake/FakeTravel.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>
#include <fake/PlaybackGames.h>

namespace Coop::Tests
{
constexpr ActorLife bay{SubjectId{711}, LifeId{2}}, grey{SubjectId{712}, LifeId{3}};
constexpr PlayerId dan{53};
constexpr ActorLife fourth{SubjectId{57}, LifeId{2}};

struct RiderGame
{
    PlayerId player;
    ActorLife body;
    FakeInventory bag;
    FakeCopies actors;
    FakePlayback playback{actors};
    FakeFollowers followers;
    FakeMounts native{playback};
    FakeTravel travel{playback};
    FakeSave files{bag, actors};
    FakeWorld objects;
    FakeDeath life{actors, travel};
    FakeMagic magic;
    FixtureGame game;
    [[nodiscard]] bool Press(ActorLife aHorse)
    {
        return native.Activate(game, body, aHorse);
    }
    RiderGame(PlayerId aPlayer, ActorLife aBody, std::optional<Destination> aStart = {})
        : player(aPlayer), body(aBody), game(world, player, ana, body,
                                             {.inventory = bag,
                                              .copies = &actors,
                                              .movement = &playback,
                                              .animation = &playback,
                                              .saves = &files,
                                              .mounts = &native,
                                              .travel = aStart ? &travel : nullptr,
                                              .companions = aStart ? &travel : nullptr,
                                              .death = &life,
                                              .objects = &objects,
                                              .magic = &magic,
                                              .followers = &followers})
    {
        magic.player = body;
        playback.onMoveTo = [this](SubjectId aMoved) { native.Unhorse(aMoved); };
        if (aStart)
        {
            travel.Stand(*aStart);
            travel.riding = [this] { return native.links.contains(body.actor); };
        }
        playback.local[body.actor] = {world, body, 20, 2, 3, 4};
    }
    void Pose(uint64_t aTick = 900)
    {
        auto point = Loop(1, aTick);
        point.next.stream.body = body;
        point.state = "Saddle";
        playback.captured = point;
        playback.Emit(playback.local.at(body.actor), point);
    }
    Interaction Dismount(std::optional<ActorSample> aLast = {})
    {
        const auto link = native.Remove(body.actor);
        game.Rides().Inputs()->Detached({link, aLast});
        return link;
    }
    const Horse& HorseAt(ActorLife aHorse = bay)
    {
        const auto* current = game.Rides().Current(aHorse.actor);
        REQUIRE(current);
        return *current;
    }
    const Driven& Ride(ActorLife aHorse = bay)
    {
        const auto& horse = HorseAt(aHorse);
        REQUIRE(std::holds_alternative<Driven>(horse.state));
        return std::get<Driven>(horse.state);
    }
};

struct RideGames
{
    RiderGame home, benGame, cyGame, late{dan, fourth};
    FixtureGame& host = home.game;
    // The horse report (800) and rider marks (900–1040) share the host clock.
    // Keep the report inside the 400 ms origin window and the marks due at playback.
    uint64_t now{1150};
    std::vector<RiderGame*> guests{&benGame, &cyGame};

    explicit RideGames(std::optional<Destination> aStart = {}, const Bag& aBag = {})
        : home(ana, first, aStart), benGame(ben, second, aStart), cyGame(cy, third, aStart)
    {
        for (auto* player : {&home, &benGame, &cyGame})
        {
            if (player == &home)
                home.files.OpenHost(host, {}, aBag);
            else
                REQUIRE(host.Join(player->player, {player->body}, aBag));
            player->game.Actors().Report(Dressed(player->body));
        }
        for (const auto horse : {bay, grey})
        {
            home.playback.local[horse.actor] = {world, horse, static_cast<uint32_t>(horse.actor), 20, 3, 4};
            host.Actors().Report(Dressed(horse));
            host.Rides().Report({horse, {}, {hall, 5}, 800});
        }
        Frame(12);
    }
    void Receive(RiderGame& aGame)
    {
        for (auto& packet : aGame.game.Outgoing())
            host.Bind(aGame.player).Receive(std::move(packet.bytes));
    }
    // A native press reaches the network only when that game drains the callbacks for its frame.
    void Submit(RiderGame& aGuest)
    {
        aGuest.game.UpdateAt(now);
        Receive(aGuest);
    }
    void Frame(int aCount = 1)
    {
        for (int i = 0; i < aCount; ++i)
        {
            if (home.travel.queue)
                home.travel.Process(*host.Trips().Gate());
            for (auto* guest : guests)
            {
                if (guest->travel.queue)
                    guest->travel.Process(*guest->game.Trips().Gate());
                Receive(*guest);
            }
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
                for (const auto* guest : guests)
                    if (packet.destination == guest->player)
                    {
                        guest->game.Bind(ana).Receive(std::move(packet.bytes));
                        break;
                    }
            for (auto* guest : guests)
                guest->game.UpdateAt(now);
            host.BetweenFrames();
            home.actors.Render();
            for (auto* guest : guests)
            {
                guest->game.BetweenFrames();
                guest->actors.Render();
            }
            ++now;
        }
    }
    void Drive(RiderGame& aDriver)
    {
        REQUIRE(aDriver.Press(bay));
        aDriver.Pose();
        Frame(8);
        REQUIRE(home.Ride().driver.player == aDriver.player);
    }
    void JoinSeat(RiderGame& aRider)
    {
        REQUIRE(aRider.Press(bay));
        aRider.Pose();
        Frame(8);
        REQUIRE(home.Ride().passengers.contains(aRider.player));
    }
};
} // namespace Coop::Tests
