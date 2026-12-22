#include <catch2/catch.hpp>
#include <harness/TestHarness/Play/ScriptChecks.h>

using namespace TestHarness::Scripts;

TEST_CASE("Script fixture distinguishes a latent false, a void call and an abandoned stack", "[harness][scripts]")
{
    Replies calls;
    const auto path = calls.Reserve();
    const auto stop = calls.Reserve();
    const auto lost = calls.Reserve();
    REQUIRE_FALSE(calls.Read(path)->done);
    calls.Complete(stop, Value{});
    calls.Complete(path, Value{false});
    calls.Complete(lost, {});
    calls.Complete(path, {}); // Releasing the callback after completion preserves the first answer.
    REQUIRE(calls.Read(path)->done);
    REQUIRE(calls.Read(path)->value);
    CHECK_FALSE(std::get<bool>(*calls.Read(path)->value));
    CHECK(std::holds_alternative<std::monostate>(*calls.Read(stop)->value));
    CHECK(calls.Read(lost)->done);
    CHECK_FALSE(calls.Read(lost)->value);
}

TEST_CASE("Script fixture never evicts pending calls or delivers a return across a load", "[harness][scripts]")
{
    Replies calls;
    const auto pending = calls.Reserve();
    const auto other = calls.Reserve();
    for (size_t i = 2; i < Replies::capacity; ++i)
        REQUIRE(calls.Reserve());
    CHECK_FALSE(calls.Reserve());
    calls.Complete(other, Value{true});
    REQUIRE(calls.Reserve());
    CHECK_FALSE(calls.Read(other));
    REQUIRE(calls.Read(pending));
    calls.Clear();
    const auto next = calls.Reserve();
    calls.Complete(pending, Value{true});
    CHECK_FALSE(calls.Read(pending));
    CHECK_FALSE(calls.Read(next)->done);
}

TEST_CASE("The VM fixture accepts only scenario calls and specific setup variables", "[harness][scripts]")
{
    CHECK(Supported("Actor", "PathToReference"));
    CHECK(Supported("ObjectReference", "MoveTo"));
    CHECK(Supported("ObjectReference", "PlaceAtMe"));
    CHECK(Supported("Scene", "IsPlaying"));
    CHECK(Supported("Keyword", "SendStoryEvent"));
    CHECK_FALSE(Supported("Keyword", "HasKeyword"));
    CHECK(Supported("CR03QuestScript", "Accepted"));
    CHECK_FALSE(Supported("CR03QuestScript", "Setup"));
    CHECK_FALSE(Supported("CompanionsRadiantQuest", "Accepted"));
    CHECK_FALSE(Supported("Game", "MoveTo"));
    CHECK_FALSE(Supported("Quest", "Reset"));
    CHECK_FALSE(Supported("Other", "PathToReference"));
    CHECK(FixtureField(0x4b2d9, "CompanionsHousekeepingScript", "PlayerOriginalRace") == Setup::PlayerRace);
    CHECK(FixtureField(0x4b2da, "CompanionsHousekeepingScript", "PlayerOriginalRace") == Setup::ReadOnly);
    CHECK(FixtureField(0xeafd5, "PlayerVampireQuestScript", "VampireStatus") == Setup::ReadOnly);
}
