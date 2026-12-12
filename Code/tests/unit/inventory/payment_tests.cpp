#include <array>
#include <catch2/catch.hpp>
#include <inventory/rules/Amounts.h>
#include <inventory/rules/Commerce.h>
#include <party/rules/Payment.h>
using namespace Coop;

TEST_CASE("Round gold once, redistribute shortfalls and keep every requested item",
          "[req:party/party-payment:R2][req:party/party-payment:R5]")
{
    const PlayerId a{9}, b{4}, c{1};
    const std::array purses{Holding{a, 1}, Holding{b, 5}, Holding{c, 5}};
    CHECK(Split(11, purses, Cost::Gold) == std::vector<Holding>{{a, 1}, {b, 4}, {c, 4}});
    CHECK(Split(1, purses, Cost::Gold) == std::vector<Holding>{{a, 0}, {b, 0}, {c, 0}});
    CHECK(Split(12, purses, Cost::Gold) == std::vector<Holding>{{a, 1}, {b, 5}, {c, 5}});
    CHECK(Split(5, purses, Cost::Goods, c) == std::vector<Holding>{{c, 2}, {a, 1}, {b, 2}});
    CHECK(Split(1, purses, Cost::Goods, b) == std::vector<Holding>{{b, 1}, {a, 0}, {c, 0}});
    const PlayerId d{10};
    const std::array uneven{Holding{a, 0}, Holding{b, 2}, Holding{c, 5}, Holding{d, 5}};
    CHECK(Split(8, uneven, Cost::Gold) == std::vector<Holding>{{a, 0}, {b, 2}, {c, 3}, {d, 3}});
    CHECK(Split(11, {}, Cost::Gold).empty());
    const std::array large{Holding{a, INT32_MAX}, Holding{b, INT32_MAX}};
    CHECK(Combined(large) == 2LL * INT32_MAX);
    CHECK(Split(INT64_MAX, large, Cost::Goods) == std::vector<Holding>{{a, INT32_MAX}, {b, INT32_MAX}});
}

TEST_CASE("Only the active quest's own player alias pools its filtered Nirnroot", "[req:party/party-payment:R5]")
{
    const ItemId root{1};
    const SubjectId quest{2}, alias{7};
    const std::array forms{ItemId{8}, root};
    const std::array filters{ItemFilter{quest, alias, forms}};
    QuantityContext context{Operation::WorldScript, {}, quest, alias, true, filters};
    CHECK(QuantitySource(context, root) == Source::Party);
    CHECK(QuantitySource(context, ItemId{5}) == Source::Personal);
    context.operation = Operation::Menu;
    CHECK(QuantitySource(context, root) == Source::Personal);
    context.operation = Operation::WorldScript;
    context.playerAlias = SubjectId{8};
    CHECK(QuantitySource(context, root) == Source::Personal);
    context.playerAlias = alias;
    context.quest = SubjectId{3};
    CHECK(QuantitySource(context, root) == Source::Personal);
    CHECK(QuantitySource(context, kGold) == Source::Party);
    context.quest = quest;
    context.active = false;
    CHECK(QuantitySource(context, root) == Source::Personal);
    context.object = SubjectId{4};
    CHECK(QuantitySource(context, root) == Source::Specific);
}

TEST_CASE("Sale and purchase are indivisible. An already applied debit returns just its shortfall",
          "[req:party/each-players-own:R4]")
{
    const Taker actor{{SubjectId{90}, LifeId{3}}};
    const Stock offer{SubjectId{1}, ItemId{2}, 3, 1, 7, 4};
    Trade trade{actor.body, offer.merchant, offer.item, offer.revision, offer.buy, Side::Buy};
    CHECK(std::get<Reason>(DecideTrade(&actor, &offer, trade, 0, 6, 0)) == Reason::Insufficient);
    trade.price = 0;
    CHECK(std::get<Reason>(DecideTrade(&actor, &offer, trade, 0, 10, 0)) == Reason::StaleOffer);
    trade.side = Side::Sell;
    trade.price = offer.sell;
    CHECK(std::get<Reason>(DecideTrade(&actor, &offer, trade, 1, 0, 3)) == Reason::Insufficient);
    CHECK(std::get<Exchange>(DecideTrade(&actor, &offer, trade, 1, 0, 4)).gold == 4);
    const Report debit{actor.body, 5, {StackKey{kGold}, -8}};
    const auto edit = DecideReport(&actor, debit, 4, 3);
    REQUIRE(edit);
    CHECK(edit.value_or(Adjustment{}).accepted == -3);
    CHECK(edit.value_or(Adjustment{}).correction == 5);
    CHECK_FALSE(DecideReport(&actor, debit, 5, 3));
    CHECK_FALSE(ApplyAmount(INT64_MIN, -1));
    CHECK_FALSE(ApplyAmount(INT64_MAX, 1));
    CHECK(Missing(-5, 2) == -2);
}

TEST_CASE("Only an unsubmitted stack edit may wait for a writer", "[items-part][req:general/once:R1]")
{
    CHECK(AfterAdjust(7, std::nullopt, 0) == FollowUp::Wait);
    CHECK(AfterAdjust(7, 3, 0) == FollowUp::Wait);
    CHECK(AfterAdjust(7, 3, 4) == FollowUp::Done);
    CHECK(AfterAdjust(3, 7, -4) == FollowUp::Done);
    CHECK(AfterAdjust(3, 7, -1) == FollowUp::Next);
    CHECK(AfterAdjust(40000, 0, INT16_MAX) == FollowUp::Next);
    CHECK(AfterAdjust(-3, 0, 0) == FollowUp::Done);
}
