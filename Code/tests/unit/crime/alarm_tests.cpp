#include <catch2/catch.hpp>
#include <crime/rules/Alarms.h>

using namespace Coop;

TEST_CASE("A deferred witness has the doer's result, and no player or ghost is a witness",
          "[CrimeRules][req:features/crime:R1][req:features/crime:E2]")
{
    const ActorLife thief{SubjectId{19}, LifeId{4}};
    CHECK(JudgeWitness(true, true, -1000, thief).awaiting == thief);
    CHECK(JudgeWitness(true, true, -5, thief).awaiting == ActorLife{});
    CHECK(JudgeWitness(true, false, -1000, thief).awaiting == ActorLife{});
    CHECK(JudgeWitness(true, true, 1).decision == WitnessDecision::Seen);
    CHECK(JudgeWitness(true, true, 0).decision == WitnessDecision::Drop);
    CHECK(JudgeWitness(true, true, -1000).decision == WitnessDecision::Drop);
    CHECK(JudgeWitness(true, false, 100).decision == WitnessDecision::Drop);
    CHECK(JudgeWitness(false, true, -100).decision == WitnessDecision::Native);
    CHECK_FALSE(HasGrudge(false, false, false, false));
    CHECK(HasGrudge(true, false, false, false));
    CHECK(HasGrudge(false, true, false, false));
    CHECK(HasGrudge(false, false, true, false));
    CHECK(HasGrudge(false, false, false, true));
}

TEST_CASE("A made item's owner can be another cell away, a placed target cannot", "[CrimeRules][req:features/crime:R1]")
{
    constexpr TheftTarget dropped{0xff004444, ItemId{0x13479}}, placed{0x34d, dropped.owner};
    constexpr TheftTarget keeper{0x13486, dropped.owner};
    CHECK(LooseAlarm(dropped, true, false, keeper.form) == keeper);
    CHECK_FALSE(LooseAlarm(dropped, true, true, 0));
    CHECK(LooseAlarm(dropped, true, true, keeper.form) == keeper);
    CHECK_FALSE(LooseAlarm(placed, false, false, keeper.form));
    CHECK(LooseAlarm(placed, false, true, 0) == placed);
    CHECK(LooseAlarm(placed, false, true, keeper.form) == placed);
    CHECK_FALSE(LooseAlarm({placed.form}, false, true, keeper.form));
}

TEST_CASE("Only a real withdrawal carries the host's owner, including stolen gold",
          "[CrimeRules][req:features/crime:R1]")
{
    HolderTarget box{{SubjectId{72}}, 72, 51};
    constexpr ItemId owner{72};
    Amount moved{StackKey{kGold}, 3};
    CHECK_FALSE(ContainerAlarm({}, box, HolderActions::Steal, {}, moved));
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

TEST_CASE("A warning selects one owner and evidence protects a quest's exact list",
          "[CrimeRules][req:features/crime:E5]")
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

TEST_CASE("Serving clears the lowest positive skill XP first in skill order", "[CrimeRules][req:features/crime:R2]")
{
    CharacterSheet sheet;
    sheet.skills[15].experience = 8;
    sheet.skills[7].experience = 8;
    sheet.skills[2].experience = 60;
    sheet.skills[5].experience = 1;
    CHECK(SentenceLoss(sheet, 0).empty());
    CHECK(SentenceLoss(sheet, 2) == SkillUpdates{{5, 0}, {7, 0}});
    CHECK(SentenceLoss(sheet, 3) == SkillUpdates{{5, 0}, {7, 0}, {15, 0}});
    CHECK(SentenceLoss(sheet, UINT32_MAX) == SkillUpdates{{2, 0}, {5, 0}, {7, 0}, {15, 0}});
}

TEST_CASE("Only violence by a party member against an NPC uses the party crime record",
          "[CrimeRules][req:features/crime:E1][req:party/between-players:R3]")
{
    CHECK(DecideViolence(false, true, false) == Accusation::Ignore);
    CHECK(DecideViolence(true, true, false) == Accusation::Party);
    CHECK(DecideViolence(true, true, true) == Accusation::Ignore);
    CHECK(DecideViolence(true, false, true) == Accusation::Native);
    CHECK(DecideViolence(true, false, false) == Accusation::Native);
}
