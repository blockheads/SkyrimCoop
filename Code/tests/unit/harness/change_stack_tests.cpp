#include <catch2/catch.hpp>
#include <harness/TestHarness/Play/ChangeStacks.h>

using namespace TestHarness;
using Json = nlohmann::json;

TEST_CASE("The change log keeps callers' stacks only for the forms and flags asked for", "[harness]")
{
    std::string error;
    CHECK_FALSE(ParseChangeStacks(Json::object(), error));
    CHECK(error.empty());

    const auto filter = ParseChangeStacks(Json{{"stacks", {0x1019F5, 0x1019DD}}, {"stack_flags", 2}}, error);
    REQUIRE(filter);
    CHECK(filter->Matches(0x1019F5, 0x2));
    CHECK(filter->Matches(0x1019DD, 0x6));
    CHECK_FALSE(filter->Matches(0x1019F5, 0x4)); // Havok's own move
    CHECK_FALSE(filter->Matches(0x1019A9, 0x2));

    const auto all = ParseChangeStacks(Json{{"stacks", {0x14}}}, error);
    REQUIRE(all);
    CHECK(all->Matches(0x14, 0x400));

    for (const auto& bad : {Json{{"stacks", Json::array()}}, Json{{"stacks", {"1019F5"}}}, Json{{"stacks", {0}}},
                            Json{{"stacks", Json(std::vector<int>(17, 1))}}, Json{{"stacks", {1}}, {"stack_flags", 0}}})
    {
        error.clear();
        CHECK_FALSE(ParseChangeStacks(bad, error));
        CHECK_FALSE(error.empty());
    }
}

TEST_CASE("The change log's stack store keeps the first hits and counts the rest", "[harness]")
{
    ChangeStackLog<int, 3> log;
    for (int i = 1; i <= 5; ++i)
        CHECK(log.Add([&](int& aEvent) { aEvent = i; }) == (i <= 3));
    std::vector<int> kept;
    log.ForEach([&](int aEvent) { kept.push_back(aEvent); });
    CHECK(kept == std::vector<int>{1, 2, 3});
    CHECK(log.Dropped() == 2);
}
