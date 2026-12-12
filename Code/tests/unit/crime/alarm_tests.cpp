#include <catch2/catch.hpp>
#include <crime/rules/Alarms.h>

using namespace Coop;

TEST_CASE("A deferred witness has the doer's result, and no player or ghost is a witness", "[CrimeRules]")
{
    CHECK(Witness(true, true, 1) == WitnessDecision::Seen);
    CHECK(Witness(true, true, 0) == WitnessDecision::Drop);
    CHECK(Witness(true, true, -1000) == WitnessDecision::Drop);
    CHECK(Witness(true, false, 100) == WitnessDecision::Drop);
    CHECK(Witness(false, true, -100) == WitnessDecision::Native);
    CHECK_FALSE(HasGrudge(false, false, false, false));
    CHECK(HasGrudge(true, false, false, false));
    CHECK(HasGrudge(false, true, false, false));
    CHECK(HasGrudge(false, false, true, false));
    CHECK(HasGrudge(false, false, false, true));
}

TEST_CASE("A made item's owner can be another cell away, a placed target cannot", "[CrimeRules]")
{
    CHECK(IllegalTake(true, false, false, true));
    CHECK_FALSE(IllegalTake(true, true, false, false));
    CHECK_FALSE(IllegalTake(true, false, true, true));
    CHECK_FALSE(IllegalTake(false, false, false, true));
    CHECK(IllegalTake(false, true, false, false));
    CHECK_FALSE(IllegalTake(false, true, true, true));
}

TEST_CASE("Only a real withdrawal carries the host's owner, including stolen gold", "[CrimeRules]")
{
    HolderTarget box{{SubjectId{72}}, 72, 51};
    constexpr ItemId owner{72};
    Amount moved{StackKey{kGold}, 3};
    const auto alarm = ContainerAlarm({}, box, HolderActions::Steal, owner, moved);
    REQUIRE(alarm);
    CHECK(alarm->stack.item.owner == owner);
    CHECK(alarm->stack.count == 3);
    CHECK_FALSE(ContainerAlarm({}, box, HolderActions::Take, owner, moved));
    moved.item.owner = ItemId{93};
    const auto individual = ContainerAlarm({}, box, HolderActions::Steal, owner, moved);
    REQUIRE(individual);
    CHECK(individual->stack.item.owner == ItemId{93});
    moved.delta = 0;
    CHECK_FALSE(ContainerAlarm({}, box, HolderActions::Steal, owner, moved));
    moved.delta = 4;
    box.id.life = LifeId{1};
    CHECK_FALSE(ContainerAlarm({}, box, HolderActions::Steal, owner, moved));
}

TEST_CASE("A warning selects one owner and evidence protects a quest's exact list", "[CrimeRules]")
{
    StackKey item{ItemId{0x12eb7}};
    CHECK_FALSE(Evidence(item, {}));
    item.owner = ItemId{51};
    CHECK(Evidence(item, {}));
    CHECK(Evidence(item, item.owner));
    CHECK_FALSE(Evidence(item, ItemId{52}));
    item.quest = true;
    CHECK_FALSE(Evidence(item, {}));
    item.quest = false;
    item.alias = SubjectId{0x100000001};
    CHECK_FALSE(Evidence(item, ItemId{51}));
}
