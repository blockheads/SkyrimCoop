#include <fake/Party.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("Reject guest-first admission and invalid holdings without consuming membership", "[router]")
{
    FakeInventory port;
    Game game(world, ana, ana, first, {.inventory = port});
    CHECK_FALSE(game.Join(ben, {second}));
    CHECK_FALSE(game.Join(ana, {first}, {{kGold, INT32_MIN}}));
    CHECK(game.Join(ana, {first}));
    CHECK_FALSE(game.Join(ben, {second}, {{mug, -1}}));
    CHECK(game.Join(ben, {second}));
}

TEST_CASE("The first seven-gold purchase wins and stale or forged offers refresh privately",
          "[Items][req:general/own-game-first:R4]")
{
    Party p({}, {{kGold, 10}});
    const auto a = p.OpenShop(mug, 2, 0, {7, 3});
    const auto b = p.OpenShop(ItemId{9}, 1, 0, {7, 3});
    p.guest.Items().TradeAt(a, Side::Buy);
    p.guest.Items().TradeAt(b, Side::Buy);
    p.Settle();
    CHECK(p.authority.Count(ben, kGold) == 3);
    CHECK(p.authority.Count(ben, mug) == 1);
    CHECK(p.authority.Count(ben, b.item) == 0);
    REQUIRE(p.guest.Items().Status()->refusal);
    CHECK(p.guest.Items().Status()->refusal.value_or(Unavailable{}).reason == Reason::Insufficient);
    auto cheap = b;
    cheap.buy = 1;
    p.guest.Items().TradeAt(cheap, Side::Buy);
    p.guest.Items().TradeAt(a, Side::Buy);
    p.Settle();
    CHECK(p.authority.Count(ben, kGold) == 3);
    CHECK(p.guest.Items().Status()->offers.at({plate, mug}).count == 1);
    CHECK(p.guest.Items().Status()->refusal.value_or(Unavailable{}).reason == Reason::StaleOffer);
    CHECK_FALSE(p.host.Items().Status()->refusal);
}

TEST_CASE("Story prices include dead players and use the actual script request", "[req:party/party-payment:R3]")
{
    Party p({{kGold, 1700}}, {{kGold, 1000}});
    p.host.SetPlayer(ben, {second, false});
    CHECK(p.authority.QuantityFor(ana, kGold, {}) == 2700);
    p.authority.Charge({}, kGold, 3000, {});
    CHECK(p.authority.Count(ana, kGold) == 0);
    CHECK(p.authority.Count(ben, kGold) == 0);
}

TEST_CASE("A sale pays only the seller and cannot be repeated from the old list",
          "[Items][req:party/each-players-own:R4]")
{
    Party p({{kGold, 3}}, {{mug, 2}});
    const auto offer = p.OpenShop(mug, 0, 10, {20, 10});
    p.guest.Items().TradeAt(offer, Side::Sell);
    p.guest.Items().TradeAt(offer, Side::Sell);
    p.Settle();
    CHECK(p.authority.Count(ben, kGold) == 10);
    CHECK(p.authority.Count(ana, kGold) == 3);
    CHECK(p.authority.Count(ben, mug) == 1);
}
