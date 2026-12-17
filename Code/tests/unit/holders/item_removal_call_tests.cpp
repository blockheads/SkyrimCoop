#include <catch2/catch.hpp>

#include <ItemRemovalCall.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace
{
struct FakeForm
{
    uint32_t formID{};
};
} // namespace

TEST_CASE("RunItemRemoval reports a nowhere removal after the call using ids read before it",
          "[inventory][item-removal-call]")
{
    FakeForm owner{0x14};
    FakeForm item{0xF};
    const FakeForm target{0xC2CE8};
    std::vector<std::string> order;
    std::vector<std::pair<uint32_t, uint32_t>> reported;

    const auto report = [&](uint32_t aOwner, uint32_t aItem) {
        order.emplace_back("report");
        reported.emplace_back(aOwner, aItem);
    };

    SECTION("reports after the engine call with form ids captured before the call mutates them")
    {
        const int result = RunItemRemoval(
            &owner, &item, 140, static_cast<const FakeForm*>(nullptr),
            [&] {
                order.emplace_back("call");
                // A temporary form can be released before 16059 returns.
                owner.formID = 0xDEADBEEF;
                item.formID = 0xDBDBDBDB;
                return 7;
            },
            report);
        CHECK(result == 7);
        CHECK(order == std::vector<std::string>{"call", "report"});
        CHECK(reported == std::vector<std::pair<uint32_t, uint32_t>>{{0x14, 0xF}});
    }

    SECTION("does not report a move to a destination container")
    {
        const int result = RunItemRemoval(
            &owner, &item, 1, &target,
            [&] {
                order.emplace_back("call");
                return 3;
            },
            report);
        CHECK(result == 3);
        CHECK(order == std::vector<std::string>{"call"});
        CHECK(reported.empty());
    }

    SECTION("does not report non-positive counts, null pointers or zero form ids")
    {
        const FakeForm zero{0};
        const auto run = [&](const FakeForm* apOwner, const FakeForm* apItem, int32_t aCount) {
            return RunItemRemoval(
                apOwner, apItem, aCount, static_cast<const FakeForm*>(nullptr),
                [&] {
                    order.emplace_back("call");
                    return 1;
                },
                report);
        };
        CHECK(run(&owner, &item, 0) == 1);
        CHECK(run(&owner, &item, -5) == 1);
        CHECK(run(nullptr, &item, 1) == 1);
        CHECK(run(&owner, nullptr, 1) == 1);
        CHECK(run(&zero, &item, 1) == 1);
        CHECK(run(&owner, &zero, 1) == 1);
        CHECK(order.size() == 6);
        CHECK(reported.empty());
    }
}
