#include <catch2/catch.hpp>
#include <holders/rules/Barter.h>
#include <holders/rules/Transfer.h>
#include <inventory/rules/Amounts.h>

namespace
{
using namespace Coop;
const StackKey gold{kGold};
const StackKey knife{ItemId{88}};

TEST_CASE("A shop exchanges whole selections against one personal purse and the actual till",
          "[barter][req:party/each-players-own:R4]")
{
    StackKey named = knife;
    named.name = "North";
    named.health = 1.2f;
    StackKey otherGold = gold;
    otherGold.owner = ItemId{31};
    const ShopStock stock{
        {SubjectId{10}, LifeId{2}}, ActionId{3}, {{knife, 1}, {gold, 4}}, 77, {{named, 2}, {gold, 6}}};
    const BarterPrice quote{stock.revision, 7, 10};
    const HolderMove buy{HolderActions::Take, {named, 2}};
    const Bag purse{{gold, 9}, {otherGold, 5}};
    const auto order = PlanBarter(stock, quote, buy, purse, nullptr);
    REQUIRE(std::holds_alternative<Sale>(order));
    const auto& sale = std::get<Sale>(order);
    CHECK(sale.player == std::vector<Amount>{{gold, -9}, {otherGold, -5}, {named, 2}});
    REQUIRE(sale.writes.size() == 3);
    CHECK(sale.writes[0].chest);
    CHECK(sale.writes[0].edit.item == named);
    CHECK(sale.writes[0].edit.delta == -2);
    CHECK(sale.writes[1].edit.delta == 9);
    CHECK(sale.writes[2].edit.item == otherGold);
    CHECK(sale.writes[2].edit.delta == 5);

    CHECK(std::get<Reason>(PlanBarter(stock, quote, buy, {{gold, 13}}, nullptr)) == Reason::Insufficient);
    CHECK(std::get<Reason>(PlanBarter(stock, {ActionId{1}, 7, 10}, buy, purse, nullptr)) == Reason::StaleOffer);
    CHECK(std::get<Reason>(PlanBarter(stock, {stock.revision, 7, 11}, buy, purse, nullptr)) == Reason::StaleOffer);
    CHECK(std::get<Reason>(PlanBarter(stock, {stock.revision, INT32_MAX, 10}, buy, purse, nullptr)) ==
          Reason::Overflow);
    CHECK(std::get<Reason>(PlanBarter(stock, quote, {HolderActions::Take, {knife, 2}}, purse, nullptr)) ==
          Reason::StaleOffer);
}

TEST_CASE("A loose shop item passes every check of an ordinary sale and is never withdrawn from stock",
          "[barter][loose][req:general/own-game-first:R4]")
{
    const ShopStock stock{{SubjectId{10}, LifeId{2}}, ActionId{3}, {{gold, 4}}, 77, {{gold, 6}}};
    const BarterPrice quote{stock.revision, 7, 10, SubjectId{5}};
    const HolderMove buy{HolderActions::Take, {knife, 1}};
    const Quantity lying{knife, 1};
    const Bag purse{{gold, 9}};
    const auto order = PlanBarter(stock, quote, buy, purse, &lying);
    REQUIRE(std::holds_alternative<Sale>(order));
    const auto& sale = std::get<Sale>(order);
    // The pickup credits the item. The sale only moves the gold.
    CHECK(sale.player == std::vector<Amount>{{gold, -7}});
    REQUIRE(sale.writes.size() == 1);
    CHECK(sale.writes[0].edit.item == gold);
    CHECK(sale.writes[0].edit.delta == 7);

    const auto refused = [&](const BarterPrice& aQuote, const HolderMove& aMove, const Bag& aPurse,
                             const Quantity& aLying) {
        const auto plan = PlanBarter(stock, aQuote, aMove, aPurse, &aLying);
        return std::holds_alternative<Reason>(plan) ? std::optional{std::get<Reason>(plan)} : std::nullopt;
    };
    CHECK(refused({ActionId{1}, 7, 10, SubjectId{5}}, buy, purse, lying) == Reason::StaleOffer);
    CHECK(refused({stock.revision, 7, 11, SubjectId{5}}, buy, purse, lying) == Reason::StaleOffer);
    CHECK(refused(quote, buy, {{gold, 6}}, lying) == Reason::Insufficient);
    CHECK(refused(quote, buy, purse, {knife, 2}) == Reason::StaleOffer);
    CHECK(refused(quote, buy, purse, {gold, 1}) == Reason::StaleOffer);
    CHECK(refused(quote, {HolderActions::Store, {knife, 1}}, {{knife, 1}}, lying) == Reason::StaleOffer);
}

TEST_CASE("Sales use the till the seller saw and cannot sell a protected stack",
          "[barter][req:party/each-players-own:R4]")
{
    const ShopStock shop{{SubjectId{12}, LifeId{1}}, ActionId{2}, {{gold, 3}}, 74, {{gold, 2}}};
    const BarterPrice price{shop.revision, 7, 5};
    const auto result = PlanBarter(shop, price, {HolderActions::Store, {knife, 1}}, {{knife, 1}}, nullptr);
    REQUIRE(std::holds_alternative<Sale>(result));
    const auto& sale = std::get<Sale>(result);
    CHECK(sale.player == std::vector<Amount>{{knife, -1}, {gold, 5}});
    REQUIRE(sale.writes.size() == 3);
    CHECK(sale.writes[0].edit.delta + sale.writes[1].edit.delta == -5);
    CHECK(sale.writes.back().chest);
    for (int i = 0; i != 3; ++i)
    {
        auto item = knife;
        item.worn = i == 0;
        item.quest = i == 1;
        item.cannotWear = i == 2;
        const auto refused = PlanBarter(shop, price, {HolderActions::Store, {item, 1}}, {{item, 1}}, nullptr);
        REQUIRE(std::holds_alternative<Reason>(refused));
        if (item.worn)
        {
            CHECK(std::get<Reason>(refused) == Reason::Equipped);
            CHECK(BarterRefusal(std::get<Reason>(refused)) == "Unequip this item before selling it.");
        }
    }
}
TEST_CASE("A sale from a worn row can use identical spare lists only",
          "[barter][req:features/items:R2]")
{
    const ShopStock shop{{SubjectId{12}, LifeId{1}}, ActionId{2}, {{gold, 50}}};
    const BarterPrice price{shop.revision, 7, 50};
    auto worn = knife;
    worn.wornLeft = true;
    auto named = knife;
    named.name = "Kept";
    const Bag bag{{knife, 2}, {worn, 1}, {named, 1}};
    const auto offer = [&](int count) {
        return PlanBarter(shop, price, {HolderActions::Store, {worn, count}}, bag, nullptr);
    };
    const auto two = offer(2);
    REQUIRE(std::holds_alternative<Sale>(two));
    CHECK(std::get<Sale>(two).player == std::vector<Amount>{{knife, -2}, {gold, 14}});
    CHECK(std::get<Reason>(offer(3)) == Reason::Equipped);
    CHECK(std::get<Reason>(PlanBarter(shop, price, {HolderActions::Store, {worn, 1}}, {{knife, 1}}, nullptr)) ==
          Reason::StaleOffer);
}

TEST_CASE("The merchant never splits a quest list or pays a second time for a mirror",
          "[barter][req:party/the-partys:R4]")
{
    auto book = knife;
    book.alias = SubjectId{0x100000001};
    ShopStock shop{{SubjectId{12}, LifeId{1}}, ActionId{2}, {{gold, 3}}, 74};
    const BarterPrice price{shop.revision, 1, 3};
    const HolderMove sell{HolderActions::Store, {book, 1}};
    const HolderMove buy{HolderActions::Take, {book, 1}};
    const Bag carried{{book, 1}};
    const auto sale = std::get<Sale>(PlanBarter(shop, price, sell, carried, nullptr));
    REQUIRE(sale.binding);
    CHECK(sale.binding->chest);
    CHECK(sale.player == std::vector<Amount>{{gold, 1}});
    CHECK(std::holds_alternative<Reason>(PlanBarter(shop, price, sell, {{book, 2}}, nullptr)));
    shop.stored = carried;
    CHECK(std::holds_alternative<Reason>(PlanBarter(shop, price, sell, carried, nullptr)));
    const auto purchase = std::get<Sale>(PlanBarter(shop, price, buy, {{gold, 1}}, nullptr));
    REQUIRE(purchase.binding);
    CHECK(purchase.binding->chest);
    CHECK(purchase.player == std::vector<Amount>{{gold, -1}});
    CHECK_FALSE(NextHolderEdit({1}, shop.stored));
    book.quest = true;
    CHECK(std::holds_alternative<Reason>(PlanBarter(shop, price, {HolderActions::Store, {book, 1}},
                                                     {{book, 1}}, nullptr)));
}

TEST_CASE("A sale can draw on the merchant's other gold lists and cannot touch protected gold",
          "[barter][req:party/each-players-own:R4]")
{
    auto marked = gold;
    marked.name = "Coins";
    auto bound = gold;
    bound.quest = true;
    ShopStock shop{{SubjectId{12}, LifeId{1}}, ActionId{2}, {{gold, 3}}, 74, {{marked, 2}}};
    const HolderMove sell{HolderActions::Store, {knife, 1}};
    const Bag owned{{knife, 1}};
    const auto plan = PlanBarter(shop, {shop.revision, 5, 5}, sell, owned, nullptr);
    REQUIRE(std::holds_alternative<Sale>(plan));
    CHECK(std::get<Sale>(plan).player == std::vector<Amount>{{knife, -1}, {gold, 3}, {marked, 2}});
    shop.carried[bound] = 5;
    CHECK(std::get<Reason>(PlanBarter(shop, {shop.revision, 6, 10}, sell, owned, nullptr)) == Reason::StaleOffer);
}

TEST_CASE("A rollback may continue only after an exact short change to the original stack", "[barter]")
{
    const HolderEdit put{knife, 2, 4};
    HolderRead after{21, {}, {{knife, 4}}, false, 2};
    const auto rest = RemainingReturn(put, after);
    REQUIRE(rest);
    CHECK(rest->delta == 2);
    CHECK(rest->before == 4);
    after.attempted = 4;
    CHECK_FALSE(RemainingReturn(put, after)); // A script consumed two during the add.
    after.attempted = 0;
    CHECK_FALSE(RemainingReturn(put, after));
    after.attempted = 2;
    const auto remove = RemainingReturn({knife, 6, -5}, after);
    REQUIRE(remove);
    CHECK(remove->delta == -3);
    CHECK(remove->before == 4);
}

TEST_CASE("A trainer receives only a guest's actual accepted debit", "[training]")
{
    constexpr PlayerId owner{1}, payer{2};
    const ActorLife teacher{SubjectId{74}, LifeId{2}};
    Report payment{{}, 1, {gold, -10}, teacher};
    REQUIRE(TrainerPayment(payer, owner, payment, -6));
    CHECK(TrainerPayment(payer, owner, payment, -6)->paid == 6);
    CHECK_FALSE(TrainerPayment(owner, owner, payment, -10));
    CHECK_FALSE(TrainerPayment(payer, owner, payment, 0));
    payment.amount.item = knife;
    CHECK_FALSE(TrainerPayment(payer, owner, payment, -10));
}

TEST_CASE("A crafted stack must name a portable recipe, including poison on a weapon", "[potions]")
{
    StackKey potion{kBrewed};
    CHECK_FALSE(potion.WellFormed());
    potion.mixture = Mixture{true, {{ItemId{0x3eb42}, 10, 0, 5, 20}}};
    REQUIRE(potion.WellFormed());
    potion.mixture->effects.front().effect = ItemId{0xff000001};
    CHECK_FALSE(potion.WellFormed());
    auto coating = knife;
    coating.poison = kBrewed;
    coating.poisonCount = 2;
    coating.mixture = Mixture{false, {{ItemId{0x3eb42}, 10, 0, 5, 20}}};
    CHECK_FALSE(coating.WellFormed());
    coating.mixture->poison = true;
    CHECK(coating.WellFormed());
}
} // namespace
