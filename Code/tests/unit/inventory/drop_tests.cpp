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
    worn.health = 1.4f;
    CHECK_FALSE(MatchesDrop({worn, -1}, stack));
    worn.health = blade.health;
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

TEST_CASE("Only a single unprotected binding can follow its real drop in the same space",
          "[Items][drops][req:features/items:E7]")
{
    StackKey journal{ItemId{0x39654}};
    journal.alias = SubjectId{0x123400000005};
    CHECK(MatchesDrop({journal, -1}, {journal, 1}));
    CHECK_FALSE((Quantity{journal, 2}.ValidDrop()));
    auto different = journal;
    different.alias = SubjectId{0x123400000006};
    CHECK_FALSE(MatchesDrop({journal, -1}, {different, 1}));
    journal.quest = true;
    CHECK_FALSE((Quantity{journal, 1}.ValidDrop()));
    CHECK((DropSite{123}.MatchesSpace(123, 0)));
    CHECK_FALSE((DropSite{123}.MatchesSpace(124, 0)));
    CHECK_FALSE((DropSite{123}.MatchesSpace(123, 9)));
    CHECK((DropSite{0, 9}.MatchesSpace(124, 9)));
    CHECK_FALSE((DropSite{0, 9}.MatchesSpace(124, 8)));
    CHECK_FALSE((DropSite{123, 9}.MatchesSpace(123, 9)));
}
