#include <array>
#include <fake/Party.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("The seller alone receives the price and every open list follows stock",
          "[item-menu][req:party/each-players-own:R4]")
{
    Party p({{goldStack, 5}}, {{plainMug, 1}});
    p.OpenShop(mug, 0, 10, {6, 3});
    InventoryOrders::TradeAt(p.guest.Items(), p.guest.Items().Status()->offers.at({plate, mug}), Side::Sell);
    CHECK(p.away.bag[plainMug] == 1);
    p.Settle();
    CHECK(p.away.bag[goldStack] == 3);
    CHECK(p.away.bag[plainMug] == 0);
    CHECK(p.home.bag[goldStack] == 5);
    CHECK(p.home.bag[plainMug] == 0);
    CHECK(p.host.Items().Status()->offers.at({plate, mug}).count == 1);
    CHECK(p.host.Items().Status()->offers == p.guest.Items().Status()->offers);
}

TEST_CASE("Two buyers compete for the last item in receipt order", "[item-menu][req:general/own-game-first:R4]")
{
    Party p({{goldStack, 10}}, {{goldStack, 10}});
    const auto offer = p.OpenShop(mug, 1, 10, {7, 3});
    InventoryOrders::TradeAt(p.guest.Items(), offer, Side::Buy);
    const bool guestFirst = GENERATE(true, false);
    if (guestFirst)
        p.Receive();
    InventoryOrders::TradeAt(p.host.Items(), offer, Side::Buy);
    p.Settle();
    CHECK(p.away.bag[goldStack] == (guestFirst ? 3 : 10));
    CHECK(p.home.bag[goldStack] == (guestFirst ? 10 : 3));
    CHECK(p.away.bag[plainMug] == (guestFirst ? 1 : 0));
    CHECK(p.home.bag[plainMug] == (guestFirst ? 0 : 1));
    CHECK(p.host.Items().Status()->offers == p.guest.Items().Status()->offers);
    CHECK(p.guest.Items().Status()->offers.at({plate, mug}).count == 0);
}

TEST_CASE("A world charge and a counted objective draw from the party. Personal spending stays local",
          "[req:party/party-payment:R5]")
{
    Party p({{goldStack, 10}, {plainMug, 6}}, {{goldStack, 12}, {plainMug, 6}});
    const std::array forms{mug};
    const std::array filters{ItemFilter{cup, plate, forms}};
    const QuantityContext objective{Operation::WorldScript, {}, cup, plate, true, filters};
    CHECK(p.authority.QuantityFor(ben, mug, objective) == 12);
    CHECK(p.authority.QuantityFor(ben, mug, {Operation::Menu}) == 6);
    const auto request = GENERATE(10, 12);
    p.authority.Charge(ben, mug, request, objective);
    p.authority.Charge({}, kGold, 7, {Operation::WorldScript});
    p.authority.Charge(ben, kGold, 2, {Operation::Personal});
    p.Settle();
    CHECK(p.home.bag[plainMug] == (12 - request) / 2);
    CHECK(p.away.bag[plainMug] == (12 - request) / 2);
    CHECK(p.home.bag[goldStack] == 7);
    CHECK(p.away.bag[goldStack] == 7);
}

TEST_CASE("Crossed debits keep signed debt until the host correction arrives", "[purse][req:general/once:R1]")
{
    Party p({}, {{goldStack, 10}});
    p.authority.Charge(ben, kGold, 7, {Operation::Personal});
    p.away.bag[goldStack] -= 8;
    p.guest.Items().Applied({goldStack, -8});
    p.Send();
    p.guest.UpdateAt(0);
    p.guest.BetweenFrames();
    CHECK(p.guest.Items().Status()->CountStack(goldStack) == -5);
    CHECK(p.away.bag[goldStack] == 0);
    p.Settle();
    CHECK(p.authority.CountStack(ben, goldStack) == 0);
    CHECK(p.guest.Items().Status()->CountStack(goldStack) == 0);
    CHECK(p.away.bag[goldStack] == 0);
}

TEST_CASE("An owner gain crossing a debit is never echoed as new income", "[purse][req:general/once:R1]")
{
    Party p;
    p.away.bag[goldStack] = 9;
    p.guest.Items().Applied({goldStack, 9});
    const bool gainFirst = GENERATE(true, false);
    if (gainFirst)
        p.Step();
    p.authority.Charge(ben, kGold, 6, {Operation::Personal});
    p.Settle();
    CHECK(p.authority.CountStack(ben, goldStack) == (gainFirst ? 3 : 9));
    CHECK(p.away.bag[goldStack] == (gainFirst ? 3 : 9));
    CHECK(p.home.bag[goldStack] == 0);
}

TEST_CASE("An applied change survives a new life while its report is in flight", "[purse][req:general/once:R1]")
{
    Party p({}, {{goldStack, 10}});
    p.away.bag[goldStack] -= 4;
    p.guest.Items().Applied({goldStack, -4});
    const ActorLife next{second.actor, LifeId{77}};
    p.host.SetPlayer(ben, {next});
    p.Settle();
    CHECK(p.authority.CountStack(ben, goldStack) == 6);
    p.authority.Charge(ben, kGold, 1, {Operation::Personal});
    p.Settle();
    CHECK(p.authority.CountStack(ben, goldStack) == 5);
    CHECK(p.away.bag[goldStack] == 5);
}

TEST_CASE("Speech changes one player's offer while both see the same stock",
          "[item-menu][req:party/each-players-own:R4]")
{
    Party p({{goldStack, 12}}, {{goldStack, 12}});
    const OfferKey key{plate, mug};
    const auto original = p.OpenShop(mug, 2, 50, {10, 5});
    InventoryOrders::Quote(p.authority, ben, key, {7, 6});
    p.Settle();
    const auto discount = p.guest.Items().Status()->offers.at(key);
    CHECK(p.host.Items().Status()->offers.at(key) == original);
    CHECK(discount.buy == 7);
    InventoryOrders::TradeAt(p.host.Items(), discount, Side::Buy);
    p.Settle();
    CHECK(p.home.bag[goldStack] == 12);
    CHECK(p.home.bag[plainMug] == 0);
    InventoryOrders::TradeAt(p.host.Items(), original, Side::Buy);
    p.Settle();
    CHECK(p.home.bag[plainMug] == 1);
    CHECK(p.home.bag[goldStack] == 2);
    const auto current = p.guest.Items().Status()->offers.at(key);
    CHECK(current.count == 1);
    CHECK(current.buy == 7);
    InventoryOrders::TradeAt(p.guest.Items(), current, Side::Buy);
    p.Settle();
    CHECK(p.away.bag[goldStack] == 5);
    CHECK(p.away.bag[plainMug] == 1);
    CHECK(p.host.Items().Status()->offers.at(key).count == 0);
    CHECK(p.host.Items().Status()->offers.at(key).sell == 5);
    CHECK(p.guest.Items().Status()->offers.at(key).sell == 6);
}

TEST_CASE("Restocking refreshes the merchant's purse and retires open offers", "[item-menu][req:features/items:R1]")
{
    Party p({}, {{plainMug, 1}});
    const auto old = p.OpenShop(mug, 0, 0, {9, 6});
    InventoryOrders::Restock(p.authority, {plate, mug}, 0, 100);
    InventoryOrders::TradeAt(p.guest.Items(), old, Side::Sell);
    p.Settle();
    CHECK(p.away.bag[plainMug] == 1);
    InventoryOrders::TradeAt(p.guest.Items(), p.guest.Items().Status()->offers.at({plate, mug}), Side::Sell);
    p.Settle();
    CHECK(p.away.bag[plainMug] == 0);
    CHECK(p.away.bag[goldStack] == 6);
}

TEST_CASE_METHOD(Party, "A queued local spend crossing a host debit counts both changes once",
                 "[purse][req:general/once:R1]")
{
    away.bag[goldStack] = 10;
    guest.Items().Applied({goldStack, 10});
    Settle();
    authority.Charge(ben, kGold, 7, {Operation::Personal});
    away.bag[goldStack] -= 8;
    guest.Items().StackChanged(kGold);
    away.reader = GENERATE(false, true);
    Step();
    if (away.reader)
    {
        CHECK(away.bag[goldStack] == 2);
        away.reader = false;
        guest.Items().ReadersFinished();
    }
    Settle();
    CHECK(authority.CountStack(ben, goldStack) == 0);
    CHECK(guest.Items().Status()->CountStack(goldStack) == 0);
    CHECK(away.bag[goldStack] == 0);
}

TEST_CASE("A counted hand-in draws from plain and stolen stacks of the same item",
          "[items][stack][req:party/party-payment:R5]")
{
    StackKey stolen{mug};
    stolen.owner = ItemId{0x51};
    Party p({{plainMug, 6}}, {{stolen, 4}});
    const std::array forms{mug};
    const std::array filters{ItemFilter{cup, plate, forms}};
    const QuantityContext objective{Operation::WorldScript, {}, cup, plate, true, filters};
    CHECK(p.authority.QuantityFor(ben, mug, objective) == 10);
    CHECK(p.authority.QuantityFor(ben, mug, {Operation::Menu}) == 4);
    p.authority.Charge(ben, mug, 10, objective);
    p.Settle();
    CHECK(p.home.bag.at(plainMug) == 0);
    CHECK(p.away.bag.at(stolen) == 0);
    CHECK(p.authority.CountStack(ben, stolen) == 0);
}

TEST_CASE("A story key already carried with an owner is not granted twice",
          "[items][stack][rewards][req:party/the-partys:R4]")
{
    StackKey stolen{mug};
    stolen.owner = ItemId{0x51};
    Party p({}, {{stolen, 1}});
    REQUIRE(p.host.Grant({mug, 1, true}));
    p.Settle();
    CHECK(p.authority.CountStack(ben, stolen) == 1);
    CHECK(p.authority.CountStack(ben, plainMug) == 0);
    CHECK(p.authority.CountStack(ana, plainMug) == 1);
}

TEST_CASE("Ordinary charges leave quest bindings and equipment to their own operations",
          "[items][stack][req:party/party-payment:R5]")
{
    auto quest = plainMug;
    quest.quest = true;
    auto worn = plainMug;
    worn.worn = true;
    Party p;
    p.away.bag = {{plainMug, 1}, {quest, 1}, {worn, 1}};
    p.guest.Items().StackChanged(mug);
    p.Settle();
    const QuantityContext menu{Operation::Menu};
    CHECK(p.authority.CountItem(ben, mug) == 3);
    CHECK(p.authority.QuantityFor(ben, mug, menu) == 1);
    p.authority.Charge(ben, mug, 3, menu);
    p.Settle();
    CHECK(p.authority.CountItem(ben, mug) == 2);
    CHECK(p.away.bag.at(quest) == 1);
    CHECK(p.away.bag.at(worn) == 1);
    CHECK(p.away.bag.at(plainMug) == 0);
    CHECK(p.guest.Items().Status()->CountStack(quest) == 1);
}

TEST_CASE("A merchant accepts the same spendable gold the menu counted", "[item-menu][req:party/each-players-own:R4]")
{
    auto owned = goldStack;
    owned.owner = ItemId{45};
    Party p({}, {{goldStack, 3}, {owned, 4}});
    const auto offer = p.OpenShop(mug, 1, 40, {6, 2});
    REQUIRE(p.authority.QuantityFor(ben, kGold, {Operation::Menu}) == 7);
    InventoryOrders::TradeAt(p.guest.Items(), offer, Side::Buy);
    p.Settle();
    CHECK(p.authority.CountItem(ben, kGold) == 1);
    CHECK(p.away.bag.at(owned) == 1);
    CHECK(p.away.CountStack(plainMug) == 1);
}

TEST_CASE("Closing a workbench reports the exact changed lists after readers release",
          "[items-part][potions][req:features/items:R2]")
{
    StackKey brewed{kBrewed};
    brewed.mixture = Mixture{false, {{ItemId{0x3eb15}, 12, 0, 15, 2}}};
    auto secondBrew = brewed;
    secondBrew.mixture->effects.front().duration = 30;
    Party p({{plainMug, 3}}, {{plainMug, 2}, {brewed, 2}, {secondBrew, 1}});
    auto made = plainMug;
    made.name = "Ben's cup";
    made.health = 1.25f;
    made.effects.push_back({ItemId{0x3eb15}, 10, 0, 30, 5});
    made.charge = 123;
    made.enchantCharge = 150;

    // 16145 and 16146 split and edit a list in place. 51415 names it without moving it.
    p.away.reader = true;
    p.away.bag[plainMug] = 1;
    p.away.bag[made] = 1;
    p.away.bag.erase(secondBrew);
    p.guest.Items().ReviewBag();
    p.guest.Items().ReviewBag();
    p.Settle();
    CHECK(p.authority.CountStack(ben, plainMug) == 2);
    p.away.reader = false;
    p.guest.Items().ReadersFinished();
    p.Settle();
    CHECK(p.authority.CountStack(ben, plainMug) == 1);
    CHECK(p.authority.CountStack(ben, made) == 1);
    CHECK(p.authority.CountStack(ben, brewed) == 2);
    CHECK(p.authority.CountStack(ben, secondBrew) == 0);
    CHECK(p.home.bag.at(plainMug) == 3);

    auto worn = made;
    worn.worn = true;
    worn.charge = 85;
    worn.poison = kBrewed;
    worn.poisonCount = 1;
    worn.mixture = Mixture{true, {{ItemId{0x3eb14}, 3, 0, 10, 1}}};
    p.away.bag.erase(made);
    p.away.bag[worn] = 1;
    p.guest.Items().StackChanged(mug);
    p.guest.Items().ReviewBag();
    p.Settle();
    CHECK(p.authority.CountStack(ben, worn) == 1);
    CHECK(p.authority.CountStack(ben, made) == 0);
    CHECK(p.authority.CountStack(ana, worn) == 0);
}

TEST_CASE("A menu close accounts only the owner's use when an incoming debit is waiting",
          "[items-part][req:general/once:R1]")
{
    Party p({}, {{goldStack, 20}});
    p.authority.Charge(ben, kGold, 4, {Operation::Personal});
    p.away.bag[goldStack] -= 6;
    p.guest.Items().ReviewBag();
    p.Settle();
    CHECK(p.away.bag.at(goldStack) == 10);
    CHECK(p.authority.CountStack(ben, goldStack) == 10);
}

TEST_CASE("A purchase equipped or consumed by its add callback cannot be granted twice",
          "[barter][items-part][req:general/once:R1]")
{
    Party p({}, {{goldStack, 10}});
    const auto offer = p.OpenShop(mug, 1, 4, {6, 3});
    const bool equip = GENERATE(true, false);
    auto worn = plainMug;
    worn.wornLeft = true;
    int adds{};
    p.away.reenter = [&] {
        if (!p.away.bag[plainMug])
            return;
        ++adds;
        p.away.bag.erase(plainMug);
        if (equip)
            p.away.bag[worn] = 1;
        p.away.reader = true;
    };
    InventoryOrders::TradeAt(p.guest.Items(), offer, Side::Buy);
    p.Settle();
    REQUIRE(adds == 1);
    p.away.reader = false;
    p.guest.Items().ReadersFinished();
    p.Settle();
    CHECK(adds == 1);
    CHECK(p.authority.CountStack(ben, plainMug) == 0);
    CHECK(p.authority.CountStack(ben, worn) == (equip ? 1 : 0));
    CHECK(p.away.bag.at(goldStack) == 4);
}
