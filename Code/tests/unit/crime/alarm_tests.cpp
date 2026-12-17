#include <catch2/catch.hpp>
#include <crime/CrimeCallTypes.h>
#include <crime/rules/Alarms.h>
#include <crime/rules/Punishment.h>
#include <crime/rules/Witness.h>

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

TEST_CASE("A caught pocket names a live NPC and a lock roll belongs to just one menu",
          "[CrimeRules][req:features/crime:E6][req:features/crime:R1]")
{
    constexpr ActorLife thief{SubjectId{7}, LifeId{3}}, npc{SubjectId{8}, LifeId{2}};
    constexpr PlayerId guest{9};
    const ActorFacts player{thief, guest, true, true};
    const ActorFacts victim{npc, PlayerId{1}, false, true};
    const Offence caught{thief, 4, npc};
    CHECK(caught.lock == 0);
    CHECK(caught.opening == 0);
    CHECK(ValidAlarm(guest, caught, player, victim, 3));
    CHECK_FALSE(ValidAlarm(guest, caught, player, victim, 4));
    CHECK_FALSE(ValidAlarm(guest, caught, player, {npc}, 0));
    CHECK_FALSE(ValidAlarm(guest, caught, {thief, guest, true, false}, victim, 0));
    CHECK_FALSE(ValidAlarm(guest, {thief, 4}, player, victim, 0));
    const Offence pick{thief, 5, {}, 0x1234, 17};
    CHECK(ValidAlarm(guest, pick, player, {}, 4));
    CHECK(CheckLock(pick, {pick.lock, 16, true}));
    CHECK(CheckLock(pick, {pick.lock, 17, false}));
    CHECK_FALSE(CheckLock(pick, {pick.lock, 17, true}));
    CHECK_FALSE(CheckLock(pick, {pick.lock + 1, 17, false}));
    CHECK_FALSE(CheckLock(pick, {pick.lock, 18, false}));
}

TEST_CASE("Only the player's slot in a warning follows the guest thief",
          "[CrimeRules][req:features/crime:E1][req:features/crime:E5]")
{
    CHECK(Warned(true, true, false) == WarningTarget::Thief);
    CHECK(Warned(false, true, false) == WarningTarget::Original);
    CHECK(Warned(true, false, false) == WarningTarget::Original);
    CHECK(Warned(true, false, true) == WarningTarget::Departed);
    CHECK(Warned(false, false, true) == WarningTarget::Original);
}
