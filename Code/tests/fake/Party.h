#pragma once
#include <catch2/catch.hpp>
#include <fake/FakeHolders.h>
#include <fake/FakeInventory.h>
#include <fake/FixtureGame.h>
#include <game/Game.h>

namespace Coop::Tests
{
constexpr WorldId world{0xF123456788889999};
constexpr PlayerId ana{0x80000011}, ben{0xFF123422}, cy{0x88000033};
constexpr ActorLife first{SubjectId{0x100000002}, LifeId{0xF0011020}},
    second{SubjectId{0x200000002}, LifeId{0xFF233443}};
constexpr SubjectId cup{0xCC88888877773333}, plate{0xD888888877773333};
constexpr ItemId mug{0xABCD001122334455};

inline const StackKey plainMug{mug}, goldStack{kGold};

inline void Tap(Game& aGame)
{
    REQUIRE(aGame.Items().PickUp(cup));
}

inline bool Hold(Game& aGame, FakeInventory& aNative)
{
    // Skyrim tries the grab before the hook sees the result.
    aNative.TryGrab(cup);
    aGame.BetweenFrames();
    return aNative.held == cup;
}

struct Party
{
    FakeInventory home, away;
    FakeHolders homeHolders{home}, awayHolders{away};
    FixtureGame host{world, ana, ana, first, {.inventory = home, .holders = &homeHolders}};
    Game guest{world, ben, ana, second, {.inventory = away, .holders = &awayHolders}};
    HostInventory& authority = *host.HostItems();

    explicit Party(const Bag& aHome = {}, const Bag& aAway = {})
    {
        REQUIRE(host.Join(ana, {first}, aHome));
        REQUIRE(host.Join(ben, {second}, aAway));
        authority.Place({cup, plainMug, true});
        home.objects[cup] = away.objects[cup] = true;
        home.stacks[cup] = away.stacks[cup] = {plainMug, 1};
        Settle();
    }
    Stock OpenShop(ItemId aItem, int32_t aCount, int32_t aTill, Prices aPrices)
    {
        const OfferKey key{plate, aItem};
        InventoryOrders::Restock(authority, key, aCount, aTill);
        InventoryOrders::Quote(authority, ana, key, aPrices);
        InventoryOrders::Quote(authority, ben, key, aPrices);
        Settle();
        return guest.Items().Status()->offers.at(key);
    }
    void Receive()
    {
        for (auto& packet : guest.Outgoing())
        {
            REQUIRE(packet.destination == ana);
            host.Bind(ben).Receive(std::move(packet.bytes));
        }
    }
    void Send()
    {
        for (auto& packet : host.Outgoing())
        {
            REQUIRE(packet.destination == ben);
            guest.Bind(ana).Receive(std::move(packet.bytes));
        }
    }
    void Step()
    {
        Receive();
        host.UpdateAt(0);
        Send();
        guest.UpdateAt(0);
        host.BetweenFrames();
        guest.BetweenFrames();
    }
    void Settle()
    {
        for (int frame = 0; frame < 5; ++frame)
            Step();
    }
};
} // namespace Coop::Tests
