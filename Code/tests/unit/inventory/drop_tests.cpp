#include <catch2/catch.hpp>
#include <inventory/rules/Drops.h>
#include <limits>

using namespace Coop;

TEST_CASE("A drop pairs only with a matching observed loss from one ordinary stack",
          "[Items][drops][req:features/items:R2]")
{
    StackKey blade{ItemId{0x12eb7}};
    blade.health = 1.3f;
    blade.name = "Soot";
    auto worn = blade;
    worn.wornLeft = true;
    const Quantity stack{blade, 1};
    CHECK(MatchesDrop({worn, -1}, stack));
    CHECK_FALSE(MatchesDrop({worn, 1}, stack));
    CHECK_FALSE(MatchesDrop({worn, -1}, {blade, 2}));
    worn.name.clear();
    CHECK_FALSE(MatchesDrop({worn, -1}, stack));
    worn = blade;
    worn.quest = true;
    CHECK_FALSE(MatchesDrop({worn, -1}, {worn, 1}));
}

TEST_CASE("The host needs one valid destination and a full debit for a drop", "[Items][drops]")
{
    const ActorLife body{SubjectId{33}, LifeId{4}};
    const Taker taker{body};
    Report debit{body, 2, {StackKey{ItemId{17}}, -2}, {}, DropSite{0x51}};
    REQUIRE(ApproveDrop(&taker, debit, -2));
    CHECK_FALSE(ApproveDrop(&taker, debit, -1));
    CHECK_FALSE(ApproveDrop(nullptr, debit, -2));
    debit.drop->world = 30;
    CHECK_FALSE(ApproveDrop(&taker, debit, -2));
    debit.drop->cell = 0;
    CHECK(ApproveDrop(&taker, debit, -2));
    debit.drop->position[2] = std::numeric_limits<float>::infinity();
    CHECK_FALSE(ApproveDrop(&taker, debit, -2));
    debit.drop->position[2] = 0;
    debit.trainer = body;
    CHECK_FALSE(ApproveDrop(&taker, debit, -2));
}
