#include <Messages/InventoryMessages.h>
#include <fake/FixtureGame.h>
#include <fake/ShopGames.h>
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

TEST_CASE("The first seven-gold purchase wins and a stale list or wrong till refreshes privately",
          "[Items][req:general/own-game-first:R4]")
{
    ShopGames shop({}, {{goldStack, 10}});
    auto& p = shop.party;
    const StackKey secondItem{ItemId{9}};
    shop.Open({{plainMug, 2}, {secondItem, 1}});
    shop.Press(p.guest, HolderActions::Take, 7, 0);
    shop.Press(p.guest, HolderActions::Take, 7, 0, secondItem);
    p.Settle();
    CHECK(p.authority.CountStack(ben, goldStack) == 3);
    CHECK(p.authority.CountStack(ben, plainMug) == 1);
    CHECK(p.authority.CountStack(ben, secondItem) == 0);
    REQUIRE(p.awayHolders.notices == std::vector<std::string>{"The merchant's stock changed. Choose again."});

    // The customer's Speech determines the price. A cheap selection still needs the current till.
    shop.Press(p.guest, HolderActions::Take, 1, 0, secondItem);
    p.Settle();
    REQUIRE(p.awayHolders.notices.size() == 2);
    CHECK(p.awayHolders.notices.back() == "The merchant's stock changed. Choose again.");
    shop.Press(p.guest, HolderActions::Take, 7, 7, secondItem);
    p.Settle();
    CHECK(p.awayHolders.notices.back() == "You no longer have enough gold or items.");
    CHECK(p.homeHolders.notices.empty());
    CHECK(p.authority.CountStack(ben, goldStack) == 3);
    CHECK(shop.Shown() == Bag{{plainMug, 1}, {secondItem, 1}, {goldStack, 7}});
    CHECK(shop.Shown() == shop.Stock());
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
    ShopGames shop({{goldStack, 3}}, {{plainMug, 2}});
    auto& p = shop.party;
    shop.Open({{goldStack, 10}});
    shop.Press(p.guest, HolderActions::Store, 10, 10);
    shop.Press(p.guest, HolderActions::Store, 10, 10);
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
