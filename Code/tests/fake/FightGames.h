#pragma once
#include <fake/FakeCombat.h>
#include <fake/FakeDeath.h>
#include <fake/FakeFollowers.h>
#include <fake/FakeMagic.h>
#include <fake/FakeStealth.h>
#include <fake/FakeTracking.h>
#include <fake/FakeWorld.h>
#include <fake/FixtureGame.h>

namespace Coop::Tests
{
struct Fighter
{
    PlayerId id;
    ActorLife body;
    FakeInventory bag;
    FakeCopies actors;
    FakeCombat native;
    FakeFollowers followers;
    FakeMagic magic;
    FakeWorld refs;
    FakeStealth stealth;
    FakeTracking tracking;
    FakePlayback playback{actors};
    FakeTravel travel{playback};
    FakeDeath life{actors, travel};
    FixtureGame game;
    Fighter(PlayerId aPlayer, ActorLife aBody, bool aMovement = false, bool aAnimation = false)
        : id(aPlayer), body(aBody),
          game(world, id, ana, body,
               {.inventory = bag, .copies = &actors, .movement = aMovement ? &playback : nullptr,
                .animation = aAnimation ? &playback : nullptr, .combat = &native, .death = &life,
                .objects = &refs, .magic = &magic, .followers = &followers, .stealth = &stealth,
                .tracking = &tracking})
    {
        magic.player = body;
    }
    void StrikeAt(ActorLife aVictim, float aDamage, float aStagger = 0)
    {
        REQUIRE(native.input);
        native.input->Landed({body, aVictim, aDamage, aStagger});
    }
};

struct FightGames
{
    Fighter home{ana, first}, guest{ben, second}, other{cy, third};
    FixtureGame& host = home.game;
    std::vector<Fighter*> guests{&guest};
    uint64_t now{1000};
    explicit FightGames(bool aMovement = false, bool aAnimation = false)
        : home(ana, first, false, aAnimation), guest(ben, second, aMovement, aAnimation)
    {
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}));
        host.Actors().Report(Dressed(first));
        host.Actors().Report(Dressed(guard));
        guest.game.Actors().Report(Dressed(second));
        Frames(14);
    }
    void JoinThird()
    {
        REQUIRE(host.Join(cy, {third}));
        guests.push_back(&other);
        other.game.Actors().Report(Dressed(third));
        Frames(14);
    }
    void Frames(int aCount = 5)
    {
        for (int i = 0; i < aCount; ++i)
        {
            now += 50;
            for (auto* player : guests)
                for (auto& packet : player->game.Outgoing())
                    host.Bind(player->id).Receive(std::move(packet.bytes));
            host.UpdateAt(now);
            for (auto& packet : host.Outgoing())
                for (const auto* player : guests)
                    if (packet.destination == player->id)
                    {
                        player->game.Bind(ana).Receive(std::move(packet.bytes));
                        break;
                    }
            host.BetweenFrames();
            for (auto* player : guests)
            {
                player->game.UpdateAt(now + 5000);
                player->game.BetweenFrames();
            }
        }
    }
};
} // namespace Coop::Tests
