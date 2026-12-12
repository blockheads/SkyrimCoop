#include <fake/ActorGames.h>

using namespace Coop;
using namespace Coop::Tests;

TEST_CASE_METHOD(Party, "A guest's /bug: every game writes its part under one id", "[bug_report][infrastructure]")
{
    guest.Actors().Report(Dressed(second));
    REQUIRE(guest.Tools().Submit("/bug the bandit froze").action == ChatAction::Ignore);
    Settle();
    const auto here = host.Tools().DrainReports();
    const auto there = guest.Tools().DrainReports();
    REQUIRE(here.size() == 1);
    REQUIRE(there.size() == 1);
    REQUIRE(here.front().part);
    CHECK(here.front().part == there.front().part);
    CHECK(here.front().part->number != ActionId{});
    CHECK(here.front().part->text == "the bandit froze");
    CHECK(here.front().part->by == "Ria");
    CHECK(here.front().host);
    CHECK_FALSE(there.front().host);
    CHECK(host.Tools().DrainReports().empty());

    CHECK(host.Tools().Submit("/bug another report").action == ChatAction::Ignore);
    Settle();
    CHECK(host.Tools().DrainReports().empty());
    CHECK(guest.Tools().DrainReports().empty());
    CHECK(guest.Tools().DrainChat().empty());
}

TEST_CASE_METHOD(Party, "/export: this game's files, named after its player, and a line saying where",
                 "[bug_report][infrastructure]")
{
    guest.Actors().Report(Dressed(second));
    Settle();
    CHECK(guest.Tools().Submit("/export").action == ChatAction::Ignore);
    Settle();
    const auto work = guest.Tools().DrainReports();
    REQUIRE(work.size() == 1);
    CHECK_FALSE(work.front().part);
    CHECK(work.front().player == "Ria");
    CHECK(host.Tools().DrainReports().empty());
    CHECK(guest.Tools().DrainReports().empty());
}
