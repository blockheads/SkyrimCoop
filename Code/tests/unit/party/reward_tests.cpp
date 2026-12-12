#include <array>
#include <catch2/catch.hpp>
#include <join/rules/Arrival.h>
#include <limits>
#include <party/rules/Rewards.h>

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
    CHECK(AcceptReward(2, 1, true, history));
    CHECK_FALSE(AcceptReward(2, 1, false, history));
    CHECK_FALSE(AcceptReward(3, 1, true, history));
    CHECK_FALSE(AcceptReward(2, 2, true, history));
    CHECK_FALSE(AcceptReward(1, 0, true, history));
}

TEST_CASE("A saved reward is exactly one well-formed story operation", "[rewards]")
{
    const StoryReward spell{Award::RemoveSpell, 0xFE010123};
    CHECK(ValidGift({.change = spell}));
    CHECK_FALSE(ValidGift({kGold, 2, false, spell}));
    CHECK_FALSE(ValidAward({Award::TeachWord}));
    CHECK_FALSE(ValidAward({static_cast<Award>(255), 33}));
    CHECK_FALSE(ValidAward(
        {.kind = Award::AdvanceSkill, .amount = std::numeric_limits<float>::infinity(), .name = "Restoration"}));
    CHECK_FALSE(ValidAward({.kind = Award::IncrementSkillBy, .count = -1, .name = "Alteration"}));
    CHECK_FALSE(ValidAward({.kind = Award::IncrementSkill, .name = std::string(129, 'a')}));
    CHECK_FALSE(ValidAward({.kind = Award::IncrementSkill, .name = std::string("AV\0AV", 5)}));
}
