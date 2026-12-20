#include <array>
#include <bit>
#include <catch2/catch.hpp>
#include <join/rules/Arrival.h>
#include <limits>
#include <party/rules/Rewards.h>
#include <scripts/ScriptCallbacks.h>
#include <scripts/rules/Invocation.h>

using namespace Coop;

TEST_CASE("One destination cursor stops before an operation requiring the installed player", "[rewards][join]")
{
    const StoryId here{28};
    const Character imported{CharacterId{5}, {SubjectId{3}, LifeId{4}}, {}, StoryId{77}, 999};
    const Gift level{.change = StoryReward{.kind = Award::IncrementSkillBy, .count = 5, .name = "OneHanded"}};
    const std::array history{Gift{kGold, 8}, level, Gift{kGold, 5}};
    const auto fresh = ResolveCharacter(imported, nullptr, here, history, CharacterSource::Joining);
    REQUIRE(fresh);
    CHECK(fresh->bag.at(StackKey{kGold}) == 8);
    CHECK(fresh->receivedThrough == 1);
    auto returned = *fresh;
    returned.receivedThrough = 2;
    const auto resumed = ResolveCharacter(returned, &returned, here, history, CharacterSource::Joining);
    REQUIRE(resumed);
    CHECK(resumed->bag.at(StackKey{kGold}) == 13);
    CHECK(resumed->receivedThrough == 3);
    const auto retained = ResolveCharacter(imported, nullptr, here, history, CharacterSource::Carried);
    REQUIRE(retained);
    CHECK(retained->bag.empty());
    CHECK(retained->receivedThrough == 3);
    const auto pending = PendingBalance(fresh->bag, Gift{kGold, 1}, history, fresh->receivedThrough);
    CHECK(pending == 13);
    CHECK_FALSE(RewardCount(pending, Gift{kGold, INT32_MAX - 12}));
    auto full = imported;
    full.bag[StackKey{kGold}] = INT32_MAX - 12;
    CHECK_FALSE(ResolveCharacter(full, nullptr, here, history, CharacterSource::Joining));
    CHECK(RewardEnd(history, 0) == 0);
    CHECK(RewardEnd(history, 1) == 2);
    const std::vector longRun(200, level);
    const auto offered = RewardEnd(longRun, 1);
    CHECK(offered == 65);
    CHECK(AcceptReward(2, 1, offered));
    CHECK(AcceptReward(65, 2, offered));
    CHECK_FALSE(AcceptReward(66, 2, offered));
    CHECK_FALSE(AcceptReward(2, 2, offered));
    CHECK_FALSE(AcceptReward(1, 0, 0));
}

TEST_CASE("A saved reward is exactly one well-formed story operation", "[rewards]")
{
    const StoryReward spell{Award::RemoveSpell, 0xFE010123};
    CHECK(ValidGift({.change = spell}));
    CHECK_FALSE(ValidGift({kGold, 2, false, spell}));
    CHECK_FALSE(ValidAward({Award::TeachWord}));
    CHECK_FALSE(ValidAward({.kind = Award::ModActorValue, .amount = -1, .name = "dragonSOULS"}));
    CHECK_FALSE(ValidAward({.kind = Award::ForceActorValue, .amount = 12, .name = "DragonSouls"}));
    CHECK_FALSE(ValidAward({std::bit_cast<Award>(uint8_t{255}), 33}));
    CHECK_FALSE(ValidAward(
        {.kind = Award::AdvanceSkill, .amount = std::numeric_limits<float>::infinity(), .name = "Restoration"}));
    CHECK_FALSE(ValidAward({.kind = Award::IncrementSkillBy, .count = -1, .name = "Alteration"}));
    CHECK_FALSE(ValidAward({.kind = Award::IncrementSkill, .name = std::string(129, 'a')}));
    CHECK_FALSE(ValidAward({.kind = Award::IncrementSkill, .name = std::string("AV\0AV", 5)}));
}

TEST_CASE("Only the dialogue picker can receive personal speech practice",
          "[scripts][rewards][req:party/each-players-own:R5]")
{
    constexpr WorldId world{31};
    constexpr PlayerId host{8}, guest{13};
    constexpr ActorLife local{SubjectId{2}, LifeId{6}}, remote{SubjectId{3}, LifeId{7}};
    const auto view = std::make_shared<const ScriptView>(ScriptView{world, host, host, {{host, local}}});
    const RewardSource persuade{.self = 0x14, .script = "FavorDialogueScript", .function = "Persuade"};
    const StoryReward speech{.kind = Award::AdvanceSkill, .amount = 10, .name = "Speechcraft"};
    const ScriptCause picked{world, {.player = guest, .character = remote}};
    for (const auto& cause : {picked, CurrentDeed(*view, picked)})
    {
        const ScriptInvocation line{view, cause};
        CHECK(line.cause.departed);
        const auto practice = line.PlanAward(persuade, speech);
        CHECK_FALSE(practice.runNative);
        CHECK_FALSE(practice.grant);
        CHECK(line.Plan({{"Actor", "ShowGiftMenu"}, 0x13486}).suppress);
    }
}

TEST_CASE("The native name and actual caller separate quest grants from personal progression",
          "[rewards][scripts][req:party/the-partys:R2]")
{
    constexpr WorldId world{31};
    constexpr PlayerId host{8}, guest{13};
    constexpr ActorLife local{SubjectId{2}, LifeId{6}}, remote{SubjectId{3}, LifeId{7}};
    constexpr uint32_t copy = 0xff123456;
    ScriptView view{world, host, host, {{host, local}, {guest, remote, ActorKey{world, remote, copy}}}};
    ScriptCallbacks vm(view, {55});
    const ScriptCause picked{world, {{}, {}, guest, remote}};
    ScriptInvocation script{vm.View(), picked};
    const StoryReward speech{.kind = Award::AdvanceSkill, .amount = 10, .name = "Speechcraft"};
    const RewardSource persuade{.self = 0x14, .script = "favorDialogueSCRIPT", .function = "Persuade"};
    const auto personal = script.PlanAward(persuade, speech).grant;
    REQUIRE(personal);
    CHECK(personal->only == guest);
    CHECK(personal->body == remote);
    const RewardSource topic{.self = 0x14, .script = "TIF__00036A32", .function = "Fragment_0"};
    for (const auto& grant : {speech, StoryReward{Award::AddSpell, 42}, StoryReward{Award::AddToFaction, 11},
                              StoryReward{Award::RemoveSpell, 42}, StoryReward{Award::RemoveFromFaction, 11}})
    {
        const auto shared = script.PlanAward(topic, grant).grant;
        REQUIRE(shared);
        CHECK(shared->only == PlayerId{});
    }
    script.cause.line = {{}, {}, host, local};
    const auto own = script.PlanAward(persuade, speech);
    CHECK(own.runNative);
    CHECK_FALSE(own.grant);
    script.cause = picked;
    script.cause.stage = 10;
    const auto stage = script.PlanAward({0x14}, speech).grant;
    REQUIRE(stage);
    CHECK(stage->only == PlayerId{});
    script.cause = picked;
    const auto perk = script.PlanAward({copy}, {Award::AddPerk, 0xabc}).grant;
    REQUIRE(perk);
    CHECK(perk->only == PlayerId{});
    const StoryReward capacity{.kind = Award::ModActorValue, .amount = 25.f, .name = "CarryWeight"};
    const auto permanent = script.PlanAward({copy}, capacity).grant;
    REQUIRE(permanent);
    CHECK(permanent->only == PlayerId{});
    CHECK_FALSE(script.PlanAward({.self = copy, .body = true}, capacity).grant);
    CHECK_FALSE(script.PlanAward({.self = copy, .equipment = true}, capacity).grant);
    const auto rank = script.Plan({{"Actor", "SetRelationshipRank"}, 99, copy});
    CHECK(rank.rankPlayer == copy);
    CHECK(rank.rankOther == 99);
    CHECK_FALSE(rank.remote);
    const auto inverse = script.Plan({{"Actor", "GetRelationshipRank"}, 0x14, 99});
    CHECK(inverse.rankPlayer == 0x14);
    CHECK(inverse.rankOther == 99);
    CHECK_FALSE(script.Plan({{"Actor", "SetRelationshipRank"}, 88, 99}).rankPlayer);
    const auto wall = script.PlanAward({0x14}, {Award::TeachWord, 0x13e22}).grant;
    REQUIRE(wall);
    CHECK(wall->only == PlayerId{});
    CHECK_FALSE(script.PlanAward({copy + 1}, {Award::AddPerk, 0xabc}).grant);
    CHECK_FALSE(script.PlanAward({.self = copy, .equipment = true}, {Award::AddPerk, 0xabc}).grant);
    StoryReward souls{.kind = Award::ModActorValue, .amount = 1, .name = "DragonSouls"};
    const auto dragon = script.PlanAward({copy}, souls).grant;
    REQUIRE(dragon);
    CHECK(dragon->only == PlayerId{});
    souls.amount = -1;
    CHECK_FALSE(script.PlanAward({copy}, souls).grant);
    CHECK_FALSE(script.PlanAward({.self = 0x14, .body = vm.BodyQuest(55)}, {Award::AddToFaction, 0xabc}).grant);
    CHECK(script.PlanAward({.self = 0x14, .body = vm.BodyQuest(56)}, {Award::AddToFaction, 0xabc}).grant);
    script.cause.personal = true;
    CHECK_FALSE(script.PlanAward({0x14}, {Award::AddSpell, 77}).grant);
    script.cause.personal = false;
    view.local = guest;
    vm.Publish(view);
    script.view = vm.View();
    CHECK_FALSE(script.PlanAward({0x14}, speech).grant);
    for (const auto& entry : kRewardNatives)
    {
        const NativeKind native(entry.type, entry.function);
        CHECK(native.award == entry.kind);
    }
    CHECK(NativeKind("actor", "mOdActoRValue").award == Award::ModActorValue);
    CHECK(NativeKind("Actor", "DamageActorValue").award == Award::None);
    CHECK(NativeKind("Quest", "AddSpell").award == Award::None);
}

TEST_CASE("A returned queued removal is not yet a revoked power or perk", "[rewards]")
{
    CharacterSheet before;
    before.perks[4] = 1;
    before.spells.push_back(5);
    CHECK(RevocationPending({Award::RemovePerk, 4}, before));
    CHECK(RevocationPending({Award::RemoveSpell, 5}, before));
    CHECK_FALSE(RevocationPending({Award::RemoveSpell, 6}, before));
    CHECK_FALSE(RevocationPending({Award::RemovePerk, 4}, {}));
}

TEST_CASE("A reward retries twice and waits a bounded time for an accepted call", "[rewards]")
{
    RewardRetry retry;
    CHECK(retry.Retry(100));
    CHECK(retry.next == 350);
    CHECK(retry.Retry(350));
    CHECK_FALSE(retry.Retry(600));
    CHECK(AwaitReward(1000, 5999));
    CHECK_FALSE(AwaitReward(1000, 6000));
}

TEST_CASE("A story outfit supplies one missing garment and leaves a worn one alone",
          "[rewards][req:party/the-partys:R4]")
{
    Gift dress{.item = ItemId{0xcee80}, .count = 1, .dress = true};
    REQUIRE(ValidGift(dress));
    StackKey held{dress.item};
    held.worn = true;
    CHECK(RewardCount(RewardBalance({{held, 1}}, dress), dress) == 1);
    CHECK(RewardCount(0, dress) == 1);
    CHECK(RewardCount(2, dress) == 2);
    dress.key = true;
    CHECK_FALSE(ValidGift(dress));
    dress.key = false;
    dress.count = 2;
    CHECK_FALSE(ValidGift(dress));
}

TEST_CASE("Field repair requests coalesce within one second and tolerate a clock reset",
          "[rewards][progress][req:party/each-players-own:R9]")
{
    CHECK(CanRequestSheet(0, {}));
    CHECK_FALSE(CanRequestSheet(1000, 1000));
    CHECK_FALSE(CanRequestSheet(1999, 1000));
    CHECK(CanRequestSheet(2000, 1000));
    CHECK(CanRequestSheet(1, 1000));
}

TEST_CASE("A story rank reaches Skyrim as the relationship's level", "[rewards][req:party/the-partys:R2]")
{
    // 20261220-055326: the ceremony made the host Ysolda's lover and the guest stayed her acquaintance.
    CHECK(RelationshipLevel(4) == 0);  // lover
    CHECK(RelationshipLevel(1) == 3);  // friend
    CHECK(RelationshipLevel(0) == 4);  // acquaintance, for which Skyrim keeps no record
    CHECK(RelationshipLevel(-4) == 8); // archnemesis
}
