#include <catch2/catch.hpp>
#include <physics/rules/Stream.h>

using namespace Coop;

TEST_CASE("A viewer's motion allowance caps a burst and refills over elapsed time",
          "[physics][stream][req:general/close-enough:R2]")
{
    const BodyBudget full{1000, 1000, 1000};
    std::vector<BodyCandidate> shelf;
    for (uint64_t i = 1; i < 30; ++i)
        shelf.push_back({{SubjectId{i}}, 100, 1});
    const auto first = SelectBodies(full, shelf, 1000);
    CHECK(first.send.size() == 10);
    CHECK(SelectBodies(first.left, shelf, 1000).send.empty());
    CHECK(SelectBodies(first.left, shelf, 1300).send.size() == 3);
    CHECK(SelectBodies(first.left, shelf, 5000).send.size() == 10);
    shelf.back().priority = 80;
    const auto urgent = shelf.back().id;
    const auto next = SelectBodies(first.left, shelf, 1200);
    REQUIRE(next.send.size() == 2);
    CHECK(next.send.front() == urgent);
}

TEST_CASE("A visible body with the largest error goes first and a waiting one gets a turn",
          "[physics][stream][req:features/physics:R1]")
{
    BodySample item{{SubjectId{85}}, ActionId{7}, 200, BodyPhase::Loose, {SubjectId{4}}, {{{4, 0, 0}}}};
    const BodyReceipt prior{100, 1000, {}};
    const auto small = BodyPriority(prior, item, 1100);
    item.parts[0].position.x = 55;
    const auto large = BodyPriority(prior, item, 1100);
    CHECK(large > small);
    item.parts[0].position.x = 1;
    CHECK(BodyPriority(prior, item, 1800) > large);
    CHECK(NearBody(item, {}));
    CHECK(NearBody(item, Location{SubjectId{4}, 4097}));
    CHECK_FALSE(NearBody(item, Location{SubjectId{4}, 8200}));
    const Location other{SubjectId{5}, 1};
    CHECK_FALSE(NearBody(item, other));
    CHECK_FALSE(NearBody(item, other, 0x3c, 0));
    CHECK_FALSE(NearBody(item, other, 0, 0x3c));
    CHECK_FALSE(NearBody(item, other, 0x3c, 0x42));
    CHECK(NearBody(item, other, 0x3c, 0x3c));
    item.parts.front().position.x = -4100;
    CHECK_FALSE(NearBody(item, other, 0x3c, 0x3c));
    item.parts.push_back({{2, 0, 0}});
    CHECK(NearBody(item, other, 0x3c, 0x3c));
}
