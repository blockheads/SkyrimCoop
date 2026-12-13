#pragma once
#include <fake/ActorGames.h>

namespace Coop::Tests
{
// Both menus point at the same NPC through their own local handles. Prices come from
// the customer's menu. The host reads the merchant's real lists on every press.
struct ShopGames
{
    static constexpr HolderMenu counter{0x13486, 22, true}, copy{counter.form, 72, true};
    static FakeCopies Merchant()
    {
        FakeCopies actors;
        actors.population = std::vector<NpcObservation>{{counter.form, counter.handle, Dressed({})}};
        return actors;
    }
    FakeCopies here = Merchant(), there;
    Party party;

    ShopGames(const Bag& aHome, const Bag& aAway) : party(aHome, aAway, &here, &there)
    {
        party.awayHolders.objects[copy.form].handle = copy.handle;
        party.Settle();
    }
    void Open(const Bag& aStock)
    {
        party.homeHolders.objects[counter.form] = {counter.handle, {}, aStock};
        party.host.Holders().Use({counter, {}, false, BarterPrice{}});
        party.guest.Holders().Use({copy, {}, false, BarterPrice{}});
        party.Settle();
        REQUIRE(Shown() == aStock);
    }
    const Bag& Stock() const
    {
        return party.homeHolders.objects.at(counter.form).items;
    }
    const Bag& Shown() const
    {
        return party.awayHolders.objects.at(copy.form).items;
    }
    void Press(Game& aGame, HolderAction aAction, int32_t aUnit, int32_t aTill, const StackKey& aItem = plainMug)
    {
        const auto menu = &aGame == &party.host ? counter : copy;
        aGame.Holders().Use({menu, HolderMove{aAction, {aItem, 1}}, false, BarterPrice{{}, aUnit, aTill}, 16.f});
    }
};
} // namespace Coop::Tests
