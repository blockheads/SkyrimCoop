#include <catch2/catch.hpp>

#include <core/SystemQuestBlob.h>

TEST_CASE("A player's own system quests are kept in its record", "[system-quests]")
{
    SystemQuestState state;
    SystemQuestState::Quest& vampire = state.Quests.emplace_back();
    vampire.Id = GameId{0, 0xEAFD5};
    vampire.Variables = {{"PlayerVampireQuestScript", "::VampireStatus_var", int32_t{2}},
                         {"PlayerVampireQuestScript", "::LastFeedTime_var", 31.5f},
                         {"PlayerVampireQuestScript", "::CureRace_var", ScriptForm{0, GameId{0, 0x13746}}},
                         {"PlayerVampireQuestScript", "::Unset_var", std::monostate{}}};
    vampire.Timers = {{"RegisterForUpdateGameTime", 12.f}};
    state.Globals = {{GameId{0, 0xEAFD6}, 1.f}};
    const std::string cBlob = SystemQuestBlob::Encode(state);
    const auto cDecoded = SystemQuestBlob::Decode(cBlob);
    REQUIRE(cDecoded);
    CHECK(*cDecoded == state);
    CHECK(SystemQuestBlob::Find(*cDecoded, GameId{0, 0xEAFD5}) != nullptr);
    CHECK(SystemQuestBlob::Find(*cDecoded, GameId{0, 0x1}) == nullptr);
    CHECK_FALSE(SystemQuestBlob::Decode(""));
    CHECK_FALSE(SystemQuestBlob::Decode(std::string("\x07", 1)));

    SECTION("A value of a kind this build does not know makes the blob none")
    {
        std::string unknown = cBlob;
        // The first variable's kind: after the version, the counts, the quest's id and the two strings.
        const size_t cKind = unknown.find("::VampireStatus_var") + std::string("::VampireStatus_var").size();
        unknown[cKind] = char(9);
        CHECK_FALSE(SystemQuestBlob::Decode(unknown));
    }
}
