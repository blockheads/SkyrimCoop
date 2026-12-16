#pragma once
#include <fake/FakeCopies.h>
#include <fake/FixtureGame.h>
#include <fake/Party.h>

namespace Coop::Tests
{
constexpr ActorLife guard{SubjectId{0x1012345678}, LifeId{42}};
constexpr ActorLife third{SubjectId{0x300000002}, LifeId{1}};

inline ActorReport Dressed(ActorLife aBody)
{
    ActorReport actor{aBody};
    actor.looks = {
        0x41, 0x13746, "Ria", true, 77, Face{{0x101, 0x102}}, {{"scar.dds", .5f, 12, 1}, {"skin.dds", 1.f, 49, 2}}};
    actor.inventory = {{ItemId{788}, 1, true}, {ItemId{1234}, 2, false}};
    actor.hands.right = ItemId{1234};
    actor.hands.leftSpell = 0x12744;
    actor.state = {27, {200, 0, 180}, {175, 0, 105}, {210, 0, 210}, 0.6f, true, true};
    return actor;
}

struct ActorGames
{
    FakeInventory homeBag, awayBag;
    FakeCopies home, away;
    FixtureGame host{world, ana, ana, first, {.inventory = homeBag, .copies = &home}};
    Game guest{world, ben, ana, second, {.inventory = awayBag, .copies = &away}};
    ActorGames()
    {
        REQUIRE(host.Join(ana, {first}));
        REQUIRE(host.Join(ben, {second}));
    }
    void Step(uint64_t aNow = 0)
    {
        for (auto& packet : guest.Outgoing())
            host.Bind(ben).Receive(std::move(packet.bytes));
        host.UpdateAt(aNow);
        for (auto& packet : host.Outgoing())
            guest.Bind(ana).Receive(std::move(packet.bytes));
        guest.UpdateAt(aNow);
        host.BetweenFrames();
        guest.BetweenFrames();
    }
    void Settle(uint64_t aNow = 0)
    {
        for (int i = 0; i < 10; ++i)
            Step(aNow);
    }
};
} // namespace Coop::Tests
