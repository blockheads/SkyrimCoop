#include <array>
#include <fake/Party.h>
using namespace Coop;
using namespace Coop::Tests;

TEST_CASE("The seller alone receives the price and every open list follows stock",
          "[item-menu][req:party/each-players-own:R4]")
{
    Party p({{kGold, 5}}, {{mug, 1}});
    p.OpenShop(mug, 0, 10, {6, 3});
    p.guest.Items().TradeAt(p.guest.Items().Status()->offers.at({plate, mug}), Side::Sell);
    CHECK(p.away.bag[mug] == 1);
    p.Settle();
    CHECK(p.away.bag[kGold] == 3);
    CHECK(p.away.bag[mug] == 0);
    CHECK(p.home.bag[kGold] == 5);
    CHECK(p.home.bag[mug] == 0);
    CHECK(p.host.Items().Status()->offers.at({plate, mug}).count == 1);
    CHECK(p.host.Items().Status()->offers == p.guest.Items().Status()->offers);
}

TEST_CASE("Two buyers compete for the last item in receipt order", "[item-menu][req:general/own-game-first:R4]")
{
    Party p({{kGold, 10}}, {{kGold, 10}});
    const auto offer = p.OpenShop(mug, 1, 10, {7, 3});
    p.guest.Items().TradeAt(offer, Side::Buy);
    const bool guestFirst = GENERATE(true, false);
    if (guestFirst)
        p.Receive();
    p.host.Items().TradeAt(offer, Side::Buy);
    p.Settle();
    CHECK(p.away.bag[kGold] == (guestFirst ? 3 : 10));
    CHECK(p.home.bag[kGold] == (guestFirst ? 10 : 3));
    CHECK(p.away.bag[mug] == (guestFirst ? 1 : 0));
    CHECK(p.home.bag[mug] == (guestFirst ? 0 : 1));
    CHECK(p.host.Items().Status()->offers == p.guest.Items().Status()->offers);
    CHECK(p.guest.Items().Status()->offers.at({plate, mug}).count == 0);
}

TEST_CASE("A world charge and a counted objective draw from the party. Personal spending stays local",
          "[req:party/party-payment:R5]")
{
    Party p({{kGold, 10}, {mug, 6}}, {{kGold, 12}, {mug, 6}});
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
    CHECK(p.home.bag[mug] == (12 - request) / 2);
    CHECK(p.away.bag[mug] == (12 - request) / 2);
    CHECK(p.home.bag[kGold] == 7);
    CHECK(p.away.bag[kGold] == 7);
}

TEST_CASE("Crossed debits keep signed debt until the host correction arrives", "[purse][req:general/once:R1]")
{
    Party p({}, {{kGold, 10}});
    p.authority.Charge(ben, kGold, 7, {Operation::Personal});
    p.away.bag[kGold] -= 8;
    p.guest.Items().Applied({kGold, -8});
    p.Send();
    p.guest.Update();
    p.guest.BetweenFrames();
    CHECK(p.guest.Items().Status()->Count(kGold) == -5);
    CHECK(p.away.bag[kGold] == 0);
    p.Settle();
    CHECK(p.authority.Count(ben, kGold) == 0);
    CHECK(p.guest.Items().Status()->Count(kGold) == 0);
    CHECK(p.away.bag[kGold] == 0);
}

TEST_CASE("An owner gain crossing a debit is never echoed as new income", "[purse][req:general/once:R1]")
{
    Party p;
    p.away.bag[kGold] = 9;
    p.guest.Items().Applied({kGold, 9});
    const bool gainFirst = GENERATE(true, false);
    if (gainFirst)
        p.Step();
    p.authority.Charge(ben, kGold, 6, {Operation::Personal});
    p.Settle();
    CHECK(p.authority.Count(ben, kGold) == (gainFirst ? 3 : 9));
    CHECK(p.away.bag[kGold] == (gainFirst ? 3 : 9));
    CHECK(p.home.bag[kGold] == 0);
}

TEST_CASE("An applied change survives a new life while its report is in flight", "[purse][req:general/once:R1]")
{
    Party p({}, {{kGold, 10}});
    p.away.bag[kGold] -= 4;
    p.guest.Items().Applied({kGold, -4});
    const ActorLife next{second.actor, LifeId{77}};
    p.host.SetPlayer(ben, {next});
    p.Settle();
    CHECK(p.authority.Count(ben, kGold) == 6);
    p.authority.Charge(ben, kGold, 1, {Operation::Personal});
    p.Settle();
    CHECK(p.authority.Count(ben, kGold) == 5);
    CHECK(p.away.bag[kGold] == 5);
}

TEST_CASE("Speech changes one player's offer while both see the same stock",
          "[item-menu][req:party/each-players-own:R4]")
{
    Party p({{kGold, 12}}, {{kGold, 12}});
    const OfferKey key{plate, mug};
    const auto original = p.OpenShop(mug, 2, 50, {10, 5});
    p.authority.Quote(ben, key, {7, 6});
    p.Settle();
    const auto discount = p.guest.Items().Status()->offers.at(key);
    CHECK(p.host.Items().Status()->offers.at(key) == original);
    CHECK(discount.buy == 7);
    p.host.Items().TradeAt(discount, Side::Buy);
    p.Settle();
    CHECK(p.home.bag[kGold] == 12);
    CHECK(p.home.bag[mug] == 0);
    p.host.Items().TradeAt(original, Side::Buy);
    p.Settle();
    CHECK(p.home.bag[mug] == 1);
    CHECK(p.home.bag[kGold] == 2);
    const auto current = p.guest.Items().Status()->offers.at(key);
    CHECK(current.count == 1);
    CHECK(current.buy == 7);
    p.guest.Items().TradeAt(current, Side::Buy);
    p.Settle();
    CHECK(p.away.bag[kGold] == 5);
    CHECK(p.away.bag[mug] == 1);
    CHECK(p.host.Items().Status()->offers.at(key).count == 0);
    CHECK(p.host.Items().Status()->offers.at(key).sell == 5);
    CHECK(p.guest.Items().Status()->offers.at(key).sell == 6);
}

TEST_CASE("Restocking refreshes the merchant's purse and retires open offers", "[item-menu][req:features/items:R1]")
{
    Party p({}, {{mug, 1}});
    const auto old = p.OpenShop(mug, 0, 0, {9, 6});
    p.authority.Restock({plate, mug}, 0, 100);
    p.guest.Items().TradeAt(old, Side::Sell);
    p.Settle();
    CHECK(p.away.bag[mug] == 1);
    p.guest.Items().TradeAt(p.guest.Items().Status()->offers.at({plate, mug}), Side::Sell);
    p.Settle();
    CHECK(p.away.bag[mug] == 0);
    CHECK(p.away.bag[kGold] == 6);
}

TEST_CASE_METHOD(Party, "A queued local spend crossing a host debit counts both changes once",
                 "[purse][req:general/once:R1]")
{
    away.bag[kGold] = 10;
    guest.Items().Applied({kGold, 10});
    Settle();
    authority.Charge(ben, kGold, 7, {Operation::Personal});
    away.bag[kGold] -= 8;
    guest.Items().StackChanged(kGold);
    away.reader = GENERATE(false, true);
    Step();
    if (away.reader)
    {
        CHECK(away.bag[kGold] == 2);
        away.reader = false;
        guest.Items().ReadersFinished();
    }
    Settle();
    CHECK(authority.Count(ben, kGold) == 0);
    CHECK(guest.Items().Status()->Count(kGold) == 0);
    CHECK(away.bag[kGold] == 0);
}
