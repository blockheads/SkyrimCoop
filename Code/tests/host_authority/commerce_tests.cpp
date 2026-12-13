#include <Messages/InventoryMessages.h>
#include <fake/FixtureGame.h>
#include <fake/Party.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("Reject guest-first admission and invalid holdings without consuming membership", "[router]")
{
    FakeInventory port;
    FixtureGame game(world, ana, ana, first, {.inventory = port});
    CHECK_FALSE(game.Join(ben, {second}));
    CHECK_FALSE(game.Join(ana, {first}, {{goldStack, INT32_MIN}}));
    CHECK(game.Join(ana, {first}));
    CHECK_FALSE(game.Join(ben, {second}, {{plainMug, -1}}));
    CHECK(game.Join(ben, {second}));
}

TEST_CASE("The first seven-gold purchase wins and stale or forged offers refresh privately",
          "[Items][req:general/own-game-first:R4]")
{
    Party p({}, {{goldStack, 10}});
    const auto a = p.OpenShop(mug, 2, 0, {7, 3});
    const auto b = p.OpenShop(ItemId{9}, 1, 0, {7, 3});
    InventoryOrders::TradeAt(p.guest.Items(), a, Side::Buy);
    InventoryOrders::TradeAt(p.guest.Items(), b, Side::Buy);
    p.Settle();
    CHECK(p.authority.CountStack(ben, goldStack) == 3);
    CHECK(p.authority.CountStack(ben, plainMug) == 1);
    CHECK(p.authority.CountStack(ben, StackKey{b.item}) == 0);
    REQUIRE(p.guest.Items().Status()->refusal);
    CHECK(p.guest.Items().Status()->refusal.value_or(Unavailable{}).reason == Reason::Insufficient);
    auto cheap = b;
    cheap.buy = 1;
    InventoryOrders::TradeAt(p.guest.Items(), cheap, Side::Buy);
    InventoryOrders::TradeAt(p.guest.Items(), a, Side::Buy);
    p.Settle();
    CHECK(p.authority.CountStack(ben, goldStack) == 3);
    CHECK(p.guest.Items().Status()->offers.at({plate, mug}).count == 1);
    CHECK(p.guest.Items().Status()->refusal.value_or(Unavailable{}).reason == Reason::StaleOffer);
    CHECK_FALSE(p.host.Items().Status()->refusal);
}

TEST_CASE("Story prices include dead players and use the actual script request", "[req:party/party-payment:R3]")
{
    Party p({{goldStack, 1700}}, {{goldStack, 1000}});
    p.host.SetPlayer(ben, {second, false});
    CHECK(p.authority.QuantityFor(ana, kGold, {}) == 2700);
    p.authority.Charge({}, kGold, 3000, {});
    CHECK(p.authority.CountStack(ana, goldStack) == 0);
    CHECK(p.authority.CountStack(ben, goldStack) == 0);
}

TEST_CASE("A sale pays only the seller and cannot be repeated from the old list",
          "[Items][req:party/each-players-own:R4]")
{
    Party p({{goldStack, 3}}, {{plainMug, 2}});
    const auto offer = p.OpenShop(mug, 0, 10, {20, 10});
    InventoryOrders::TradeAt(p.guest.Items(), offer, Side::Sell);
    InventoryOrders::TradeAt(p.guest.Items(), offer, Side::Sell);
    p.Settle();
    CHECK(p.authority.CountStack(ben, goldStack) == 10);
    CHECK(p.authority.CountStack(ana, goldStack) == 3);
    CHECK(p.authority.CountStack(ben, plainMug) == 1);
}

TEST_CASE("Handing in a mix preserves the exact unspent stacks", "[inventory][payment]")
{
    StackKey named{mug};
    named.name = "From Helgen";
    Party p({}, {{plainMug, 2}, {named, 4}});
    const std::array forms{mug};
    const std::array filters{ItemFilter{cup, plate, forms}};
    const QuantityContext objective{Operation::WorldScript, {}, cup, plate, true, filters};
    p.authority.Charge(ben, mug, 3, objective);
    p.Settle();
    CHECK(p.authority.CountStack(ben, plainMug) == 0);
    CHECK(p.authority.CountStack(ben, named) == 3);
    CHECK(p.away.bag.at(named) == 3);
}

TEST_CASE("A forged purse report cannot spend another player's gold or suppress the sender's next receipt",
          "[purse][req:party/each-players-own:R4][req:general/once:R1]")
{
    Party p({{goldStack, 20}}, {{goldStack, 30}});
    Session sender(world, ben, ana);
    sender.Send(MessageFrom<RequestAmount>({first, 900, {goldStack, -10}}));
    const auto input = p.host.Bind(ben);
    input.Receive(sender.Outgoing().front().bytes);

    p.away.bag[goldStack] -= 7;
    p.guest.Items().Applied({goldStack, -7});
    const auto spend = p.guest.Outgoing();
    REQUIRE(spend.size() == 1);
    input.Receive(spend.front().bytes);
    input.Receive(spend.front().bytes);
    p.host.UpdateAt(0);
    CHECK(p.authority.CountStack(ana, goldStack) == 20);
    CHECK(p.authority.CountStack(ben, goldStack) == 23);
    p.Settle();
    CHECK(p.home.bag.at(goldStack) == 20);
    CHECK(p.away.bag.at(goldStack) == 23);
}
