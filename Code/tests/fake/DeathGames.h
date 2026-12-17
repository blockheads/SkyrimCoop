#pragma once
#include <fake/ActorGames.h>
#include <fake/FakeCombat.h>
#include <fake/FakeDeath.h>
#include <fake/FakeMagic.h>
#include <fake/FixtureGame.h>
#include <fake/TravelGames.h>

namespace Coop::Tests
{
struct DeathGame
{
    FakeInventory items;
    FakeCopies copies;
    FakePlayback movement{copies};
    FakeTravel travel{movement};
    FakeCombat combat;
    FakeMagic magic;
    FakeDeath death{copies, travel};
    FixtureGame game;

    DeathGame(PlayerId aPlayer, ActorLife aBody)
        : game(world, aPlayer, ana, aBody,
               {.inventory = items, .copies = &copies, .movement = &movement,
                .combat = aPlayer == ana ? &combat : nullptr, .travel = &travel, .death = &death, .magic = &magic})
    {
        magic.player = aBody;
        travel.Stand(inn);
        copies.player = Dressed(aBody);
    }
    void Frame(uint64_t aNow)
    {
        travel.Process(*game.Trips().Gate());
        const bool listed = death.ragdoll;
        game.UpdateAt(aNow);
        game.BetweenFrames();
        death.Step(listed);
        copies.Render();
    }
};

struct DeathGames
{
    DeathGame home{ana, first}, away{ben, second}, witness{cy, third};
    FixtureGame& host = home.game;
    FixtureGame& guest = away.game;
    uint64_t now{1000};
    DeathGames()
    {
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}, {{goldStack, 47}}));
        REQUIRE(host.Join(cy, {third}));
        Frames(20);
        for (auto* game : {&host, &guest, &witness.game})
            static_cast<void>(game->Tools().DrainChat());
    }
    void Frames(unsigned aCount = 1)
    {
        for (unsigned i = 0; i < aCount; ++i)
        {
            Deliver(HostFrame());
            away.Frame(now);
            witness.Frame(now);
        }
    }
    // One host frame, its packets held back (they cross the guests' on the wire) until Deliver.
    [[nodiscard]] std::vector<Packet> HostFrame()
    {
        for (auto& packet : guest.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        for (auto& packet : witness.game.Outgoing())
            host.Bind(cy).Receive(std::move(packet.bytes));
        now += 16;
        home.Frame(now);
        return host.Outgoing();
    }
    void Deliver(std::vector<Packet> aPackets)
    {
        for (auto& packet : aPackets)
            (packet.destination == ben ? guest : witness.game).Bind(ana).Receive(std::move(packet.bytes));
    }
    void Send(PlayerId aSender, const RequestMessage& aMessage, WorldId aWorld = world)
    {
        Session sender(aWorld, aSender, ana);
        sender.Send(aMessage);
        for (auto& packet : sender.Outgoing())
            host.Bind(aSender).Receive(std::move(packet.bytes));
    }
};
} // namespace Coop::Tests
